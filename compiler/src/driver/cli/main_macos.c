#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "../common/source_build.h"
#include "../host/linux/driver_linux_sources.h"
#include "../host/linux/driver_linux_temp.h"
#include "../host/macos/native_macos_libraries.h"
#include "../host/macos/native_macos_image.h"
#include "../host/macos/package_macos.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    const char *destination;
    const char *executable;
    MacNativeValidation *native;
    int retain_generated;
} MacOutput;

static char *with_extension(const char *path, const char *extension) {
    size_t base = strlen(path) - 4, suffix = strlen(extension);
    if (base > SIZE_MAX - suffix - 1)
        return NULL;
    char *result = malloc(base + suffix + 1);
    if (result) {
        memcpy(result, path, base);
        memcpy(result + base, extension, suffix + 1);
    }
    return result;
}

static char *temporary_path(const char *destination, int *fd) {
    static const char suffix[] = ".vo4-XXXXXX";
    size_t length = strlen(destination);
    if (length > SIZE_MAX - sizeof(suffix))
        return NULL;
    char *path = malloc(length + sizeof(suffix));
    if (!path)
        return NULL;
    memcpy(path, destination, length);
    memcpy(path + length, suffix, sizeof(suffix));
    *fd = mkstemp(path);
    if (*fd < 0) {
        free(path);
        return NULL;
    }
    return path;
}

static mode_t output_mode(mode_t desired) {
    mode_t mask = umask(0);
    umask(mask);
    return desired & ~mask;
}

static int remove_temporary(const char *path) {
    if (unlink(path) && errno != ENOENT) {
        fprintf(stderr, "could not remove temporary output '%s': %s\n", path, strerror(errno));
        return 0;
    }
    return 1;
}

static int save_generated(void *context, FILE *generated) {
    MacOutput *output = context;
    int fd = -1, ok = 0;
    char *path = temporary_path(output->destination, &fd);
    FILE *file = path ? fdopen(fd, "wb") : NULL;
    if (!file) {
        if (fd >= 0 && close(fd))
            fputs("could not close temporary C output\n", stderr);
        goto cleanup;
    }
    char buffer[8192];
    size_t count;
    int copied = !fflush(generated) && !fseek(generated, 0, SEEK_SET);
    while (copied && (count = fread(buffer, 1, sizeof(buffer), generated)) != 0)
        if (fwrite(buffer, 1, count, file) != count)
            copied = 0;
    ok = copied && !ferror(generated) && !ferror(file) && !fchmod(fd, output_mode(0666));
    if (fclose(file))
        ok = 0;
    if (ok && rename(path, output->destination))
        ok = 0;
cleanup:
    if (path) {
        if (!ok && !remove_temporary(path))
            ok = 0;
        free(path);
    }
    if (!ok)
        fprintf(stderr, "could not save generated C file '%s'\n", output->destination);
    return ok;
}

static int is_native_executable(const char *path) {
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned char cpu[4] = {0x0c, 0, 0, 1};
#elif defined(__x86_64__)
    const unsigned char cpu[4] = {0x07, 0, 0, 1};
#else
    return 0;
#endif
    const unsigned char magic[4] = {0xcf, 0xfa, 0xed, 0xfe};
    const unsigned char executable[4] = {2, 0, 0, 0};
    unsigned char header[32];
    struct stat info;
    FILE *file = fopen(path, "rb");
    int ok = file && !fstat(fileno(file), &info) && S_ISREG(info.st_mode) &&
             info.st_size >= (off_t)sizeof(header) &&
             fread(header, 1, sizeof(header), file) == sizeof(header) &&
             !memcmp(header, magic, 4) && !memcmp(header + 4, cpu, 4) &&
             !memcmp(header + 12, executable, 4);
    if (ok) {
        uint32_t count = (uint32_t)header[16] | (uint32_t)header[17] << 8 |
                         (uint32_t)header[18] << 16 | (uint32_t)header[19] << 24;
        uint32_t size = (uint32_t)header[20] | (uint32_t)header[21] << 8 |
                        (uint32_t)header[22] << 16 | (uint32_t)header[23] << 24;
        ok = count && count <= size / 8 && (uint64_t)size <= (uint64_t)info.st_size - sizeof(header);
    }
    if (file && fclose(file))
        ok = 0;
    return ok;
}

static int build_executable(void *context) {
    MacOutput *output = context;
    const char *backend = getenv("VO4_TCC");
    if (!backend || !*backend)
        backend = "tcc";
    int fd = -1, ok = 0, status, created = 0;
    char directory[] = "/tmp/vo4-macos-XXXXXX";
    char built[sizeof(directory) + sizeof("/executable")];
    char *path = NULL;
    char **arguments = NULL;
    char (*snapshot_arguments)[96] = NULL;
    FILE *input = NULL, *destination = NULL;
    size_t snapshot_count = vo4_macos_snapshot_count(output->native->snapshots);
    if (snapshot_count > SIZE_MAX / sizeof(*arguments) - 12 ||
        !(arguments = calloc(snapshot_count + 12, sizeof(*arguments))) ||
        (snapshot_count && !(snapshot_arguments = calloc(snapshot_count, sizeof(*snapshot_arguments))))) {
        fputs("could not allocate native linking arguments\n", stderr);
        goto cleanup;
    }
    if (!mkdtemp(directory))
        goto cleanup;
    created = 1;
    snprintf(built, sizeof(built), "%s/executable", directory);
    size_t n = 0;
    arguments[n++] = (char *)backend;
    arguments[n++] = "-std=c99";
    arguments[n++] = "-o";
    arguments[n++] = built;
    arguments[n++] = (char *)output->destination;
    if (snapshot_count) {
        arguments[n++] = "-x";
        arguments[n++] = "binary";
        for (size_t i = 0; i < snapshot_count; ++i) {
            int written = snprintf(snapshot_arguments[i], sizeof(snapshot_arguments[i]),
                                   "vo4-snapshot-fd-%d-%zu.dylib",
                                   vo4_macos_snapshot_fd(output->native->snapshots, i),
                                   vo4_macos_snapshot_size(output->native->snapshots, i));
            if (written < 0 || (size_t)written >= sizeof(snapshot_arguments[i]))
                goto cleanup;
            arguments[n++] = snapshot_arguments[i];
        }
        arguments[n++] = "-x";
        arguments[n++] = "none";
    }
    arguments[n++] = "-lm";
    pid_t child = fork();
    if (child < 0)
        goto cleanup;
    if (!child) {
        for (size_t i = 0; i < snapshot_count; ++i) {
            int snapshot = vo4_macos_snapshot_fd(output->native->snapshots, i);
            int flags = fcntl(snapshot, F_GETFD);
            if (flags < 0 || fcntl(snapshot, F_SETFD, flags & ~FD_CLOEXEC) < 0) {
                fputs("could not pass native library snapshot to TinyCC\n", stderr);
                _exit(127);
            }
        }
        execvp(backend, arguments);
        fprintf(stderr, "could not start TinyCC '%s': %s\n", backend, strerror(errno));
        _exit(127);
    }
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status)) {
        if (snapshot_count)
            fputs("native linking failed; ensure TinyCC supports Vo4 snapshots\n", stderr);
        goto cleanup;
    }
    if (!is_native_executable(built)) {
        fputs("C backend did not produce a native macOS executable\n", stderr);
        goto cleanup;
    }
    if (snapshot_count && !vo4_verify_macos_native_image(built, output->native->snapshots))
        goto cleanup;
    input = fopen(built, "rb");
    path = temporary_path(output->executable, &fd);
    if (!input || !path)
        goto cleanup;
    destination = fdopen(fd, "wb");
    if (!destination)
        goto cleanup;
    fd = -1;
    char buffer[8192];
    size_t count;
    int copied = 1;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
        if (fwrite(buffer, 1, count, destination) != count) {
            copied = 0;
            break;
        }
    if (!copied || ferror(input) || ferror(destination) || fflush(destination) ||
        fchmod(fileno(destination), output_mode(0777)))
        goto cleanup;
    if (fclose(destination)) {
        destination = NULL;
        goto cleanup;
    }
    destination = NULL;
    if (fclose(input)) {
        input = NULL;
        goto cleanup;
    }
    input = NULL;
    if (!remove_temporary(built))
        goto cleanup;
    if (rmdir(directory)) {
        fprintf(stderr, "could not remove temporary compiler directory: %s\n", strerror(errno));
        goto cleanup;
    }
    created = 0;
    if (!vo4_release_macos_snapshots(output->native->snapshots)) {
        output->native->snapshots = NULL;
        goto cleanup;
    }
    output->native->snapshots = NULL;
    if (rename(path, output->executable))
        goto cleanup;
    ok = 1;
cleanup:
    if (destination && fclose(destination))
        ok = 0;
    if (input && fclose(input))
        ok = 0;
    if (fd >= 0 && close(fd))
        ok = 0;
    if (path) {
        if (!ok && !remove_temporary(path))
            ok = 0;
        free(path);
    }
    if (created) {
        if (!remove_temporary(built))
            ok = 0;
        if (rmdir(directory)) {
            fprintf(stderr, "could not remove temporary compiler directory: %s\n", strerror(errno));
            ok = 0;
        }
    }
    free(snapshot_arguments);
    free(arguments);
    if (!ok)
        fputs(output->retain_generated ?
              "TinyCC failed to build the executable; generated C was retained\n" :
              "TinyCC failed to build the executable\n", stderr);
    return ok;
}

static int build_package_executable(const char *source, const char *destination, MacNativeValidation *native) {
    MacOutput output = {source, destination, native, 0};
    return build_executable(&output);
}

int main(int argc, char **argv) {
    int emit_only = 0, count = 0, status = 1;
    unsigned disabled = 0;
    if (argc > 1 && (!strcmp(argv[1], "build") || !strcmp(argv[1], "update"))) {
        int update = !strcmp(argv[1], "update"), locked = 0, offline = 0;
        const char *target = NULL;
        for (int i = 2; i < argc; ++i) {
            if (!update && !strcmp(argv[i], "--locked") && !locked)
                locked = 1;
            else if (!update && !strcmp(argv[i], "--offline") && !offline)
                offline = 1;
            else if (!update && !strcmp(argv[i], "--no-weak-sets") && !(disabled & VO4_DISABLE_WEAK_SETS))
                disabled |= VO4_DISABLE_WEAK_SETS;
            else if (!update && !strcmp(argv[i], "--no-weak-map-keys") && !(disabled & VO4_DISABLE_WEAK_MAP_KEYS))
                disabled |= VO4_DISABLE_WEAK_MAP_KEYS;
            else if (update && !target && argv[i][0] != '-')
                target = argv[i];
            else {
                fputs("usage: vo4c build [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]\n"
                      "       vo4c update [dependency.path]\n", stderr);
                return 2;
            }
        }
        return vo4_build_macos_package(locked, update, target, disabled, build_package_executable);
    }
    const char **inputs = calloc((size_t)argc, sizeof(*inputs));
    const char **headers = calloc((size_t)argc, sizeof(*headers));
    const char **libraries = calloc((size_t)argc, sizeof(*libraries));
    size_t header_count = 0, library_count = 0;
    const char *destination = NULL;
    Vo4Source *sources = NULL;
    LinuxProjectSources project = {0};
    LinuxSourceFiles files = {0};
    MacNativeValidation native = {0};
    char *c_path = NULL, *exe_path = NULL;
    if (!inputs || !headers || !libraries) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--emit-c") && !emit_only)
            emit_only = 1;
        else if (!strcmp(argv[i], "--no-weak-sets") && !(disabled & VO4_DISABLE_WEAK_SETS))
            disabled |= VO4_DISABLE_WEAK_SETS;
        else if (!strcmp(argv[i], "--no-weak-map-keys") && !(disabled & VO4_DISABLE_WEAK_MAP_KEYS))
            disabled |= VO4_DISABLE_WEAK_MAP_KEYS;
        else if (!strcmp(argv[i], "--c-header")) {
            if (++i == argc)
                goto usage;
            headers[header_count++] = argv[i];
        } else if (!strcmp(argv[i], "--native-lib")) {
            if (++i == argc)
                goto usage;
            libraries[library_count++] = argv[i];
        } else if (argv[i][0] == '-')
            goto usage;
        else
            inputs[count++] = argv[i];
    }
    if (emit_only && count > 1 && driver_linux_has_extension(inputs[count - 1], ".c"))
        destination = inputs[--count];
    if (!count)
        goto usage;
    for (int i = 0; i < count; ++i)
        if (!driver_linux_has_extension(inputs[i], ".vo4"))
            goto usage;
    if (!driver_linux_prepare_sources(inputs, (size_t)count, &sources, &project))
        goto cleanup;
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], "");
    if (!project.root || !c_path || (!emit_only && !exe_path) || !driver_linux_open_source_files(&files)) {
        fputs("could not prepare compiler output\n", stderr);
        goto cleanup;
    }
    native.headers = (LinuxNativeHeaders){headers, header_count};
    native.libraries = libraries;
    native.library_count = library_count;
    MacOutput output = {destination ? destination : c_path, exe_path, &native, 1};
    Vo4SourceBuild build = {sources, (size_t)count, files.generated, files.declarations, files.symbols,
                            emit_only, disabled, driver_linux_load_module, &project,
                            emit_only ? vo4_validate_macos_native_emit : vo4_validate_macos_native_build,
                            &native,
                            save_generated, build_executable, &output};
    if (driver_run_source_build(&build))
        status = 0;
    goto cleanup;
usage:
    fputs("usage: vo4c [--emit-c] [--c-header path] [--native-lib path] [--no-weak-sets] [--no-weak-map-keys] source.vo4 [more.vo4 ...] [output.c]\n", stderr);
    status = 2;
cleanup:
    if (!vo4_release_macos_snapshots(native.snapshots))
        status = 1;
    if (!driver_linux_close_source_files(&files))
        status = 1;
    if (sources)
        driver_linux_release_sources(sources, (size_t)count);
    driver_linux_release_project_sources(&project);
    free(exe_path);
    free(c_path);
    free(libraries);
    free(headers);
    free(inputs);
    return status;
}
