#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "native_linux_headers.h"
#include "native_linux_libraries.h"
#include "native_linux_link.h"
#include "package_linux.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct LoadedModule {
    Vo4Source *sources;
    size_t count;
    struct LoadedModule *next;
} LoadedModule;

typedef struct {
    char *root;
    LoadedModule *loaded;
} Project;

static int has_extension(const char *path, const char *extension) {
    size_t length = strlen(path), suffix = strlen(extension);
    return length > suffix && !strcmp(path + length - suffix, extension);
}

static char *join_path(const char *directory, const char *name) {
    size_t a = strlen(directory), b = strlen(name);
    if (a > SIZE_MAX - b - 2)
        return NULL;
    char *result = malloc(a + b + 2);
    if (result)
        sprintf(result, "%s/%s", directory, name);
    return result;
}

static char *read_source(const char *path) {
    FILE *file = fopen(path, "rb");
    char *text = NULL;
    long length;
    if (!file)
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        (uintmax_t)length < SIZE_MAX && !fseek(file, 0, SEEK_SET)) {
        text = malloc((size_t)length + 1);
        if (text) {
            if (fread(text, 1, (size_t)length, file) != (size_t)length ||
                memchr(text, 0, (size_t)length)) {
                free(text);
                text = NULL;
            } else {
                text[length] = 0;
            }
        }
    }
    if (fclose(file)) {
        free(text);
        return NULL;
    }
    return text;
}

static void release_sources(Vo4Source *sources, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free((void *)sources[i].path);
        free((void *)sources[i].text);
    }
    free(sources);
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(((const Vo4Source *)a)->path, ((const Vo4Source *)b)->path);
}

static int load_module(void *context, const char *name, const Vo4Source **result, size_t *count) {
    Project *project = context;
    char *directory = join_path(project->root, name);
    DIR *dir = directory ? opendir(directory) : NULL;
    LoadedModule *batch = NULL;
    size_t capacity = 0;
    int ok = 0;
    if (!dir)
        goto cleanup;
    batch = calloc(1, sizeof(*batch));
    if (!batch)
        goto cleanup;
    batch->next = project->loaded;
    project->loaded = batch;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (!errno)
                ok = 1;
            break;
        }
        if (!has_extension(entry->d_name, ".vo4"))
            continue;
        char *path = join_path(directory, entry->d_name);
        struct stat info;
        if (!path)
            break;
        if (stat(path, &info)) {
            free(path);
            break;
        }
        if (!S_ISREG(info.st_mode)) {
            free(path);
            continue;
        }
        if (batch->count == capacity) {
            if (capacity > SIZE_MAX / sizeof(*batch->sources) / 2) {
                free(path);
                break;
            }
            size_t next = capacity ? capacity * 2 : 8;
            Vo4Source *grown = realloc(batch->sources, next * sizeof(*grown));
            if (!grown) {
                free(path);
                break;
            }
            batch->sources = grown;
            capacity = next;
        }
        Vo4Source *source = &batch->sources[batch->count++];
        source->path = path;
        source->text = read_source(path);
        if (!source->text)
            break;
    }
    if (closedir(dir))
        ok = 0;
    dir = NULL;
    if (ok && batch->count) {
        qsort(batch->sources, batch->count, sizeof(*batch->sources), compare_sources);
        *result = batch->sources;
        *count = batch->count;
    } else {
        ok = 0;
    }
cleanup:
    if (dir)
        closedir(dir);
    free(directory);
    return ok;
}

static int reject_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context;
    (void)generated;
    (void)declarations;
    long size = ftell(symbols);
    if (size < 0) {
        fputs("could not inspect external declarations\n", stderr);
        return 0;
    }
    if (size) {
        fputs("native interoperability is not supported by the Linux driver\n", stderr);
        return 0;
    }
    return 1;
}

static int validate_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    LinuxNativeValidation *native = context;
    return vo4_validate_linux_headers(&native->headers, generated, declarations, symbols) &&
           vo4_validate_linux_libraries(symbols, native->libraries, native->library_count);
}

static int validate_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    LinuxNativeValidation *native = context;
    if (!vo4_validate_linux_headers(&native->headers, generated, declarations, symbols))
        return 0;
    if (fseek(symbols, 0, SEEK_END) || ftell(symbols) < 0) {
        fputs("could not inspect external declarations\n", stderr);
        return 0;
    }
    if (ftell(symbols) && !native->library_count) {
        fputs("external functions require explicitly supplied native libraries\n", stderr);
        return 0;
    }
    if (!vo4_stage_linux_libraries(symbols, native->libraries, native->library_count, &native->snapshots))
        return 0;
    const LinuxNativeSnapshotKind *kinds = vo4_linux_snapshot_kinds(native->snapshots);
    for (size_t i = 0; i < vo4_linux_snapshot_count(native->snapshots); ++i)
        if (kinds[i] == VO4_LINUX_NATIVE_SHARED) {
            fputs("Linux shared libraries are supported only for emit-only inspection\n", stderr);
            return 0;
        }
    return 1;
}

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
    size_t length = strlen(destination);
    static const char suffix[] = ".vo4-XXXXXX";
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

static int save_generated(FILE *generated, const char *destination) {
    int fd = -1, ok = 0;
    char *path = temporary_path(destination, &fd);
    FILE *file = path ? fdopen(fd, "wb") : NULL;
    if (!file) {
        if (fd >= 0)
            close(fd);
        goto cleanup;
    }
    char buffer[8192];
    size_t count;
    int copied = !fflush(generated) && !fseek(generated, 0, SEEK_SET);
    while (copied && (count = fread(buffer, 1, sizeof(buffer), generated)) != 0)
        if (fwrite(buffer, 1, count, file) != count) {
            copied = 0;
            break;
        }
    ok = copied && !ferror(generated) && !ferror(file) && !fchmod(fd, output_mode(0666));
    if (fclose(file))
        ok = 0;
    if (ok && rename(path, destination))
        ok = 0;
cleanup:
    if (path) {
        if (!ok)
            unlink(path);
        free(path);
    }
    if (!ok)
        fprintf(stderr, "could not save generated C file '%s'\n", destination);
    return ok;
}

static int build_executable(const char *source, const char *destination) {
    int fd = -1, status, ok = 0;
    char *path = temporary_path(destination, &fd);
    const char *backend = getenv("VO4_TCC");
    if (!backend || !*backend)
        backend = "tcc";
    if (!path)
        goto cleanup;
    if (fchmod(fd, output_mode(0777))) {
        close(fd);
        goto cleanup;
    }
    if (close(fd))
        goto cleanup;
    pid_t child = fork();
    if (child < 0)
        goto cleanup;
    if (!child) {
        execlp(backend, backend, "-std=c99", "-o", path, source, "-lm", (char *)NULL);
        fprintf(stderr, "could not start TinyCC '%s': %s\n", backend, strerror(errno));
        _exit(127);
    }
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status))
        goto cleanup;
    struct stat info;
    if (stat(path, &info) || !S_ISREG(info.st_mode) || !info.st_size) {
        fputs("TinyCC did not produce an executable\n", stderr);
        goto cleanup;
    }
    if (rename(path, destination))
        goto cleanup;
    ok = 1;
cleanup:
    if (path) {
        if (!ok)
            unlink(path);
        free(path);
    }
    if (!ok)
        fputs("TinyCC failed to build the executable; generated C was retained\n", stderr);
    return ok;
}

static int build_native_executable(const char *source, const char *destination, FILE **symbols,
                                   LinuxNativeSnapshots **snapshots) {
    int fd = -1, ok = 0;
    char *path = temporary_path(destination, &fd);
    if (!path)
        goto cleanup;
    if (fchmod(fd, output_mode(0777)))
        goto cleanup;
    if (close(fd)) {
        fd = -1;
        goto cleanup;
    }
    fd = -1;
    if (!vo4_link_linux_native(source, path, *symbols, *snapshots))
        goto cleanup;
    int closed = fclose(*symbols);
    *symbols = NULL;
    if (closed) {
        fputs("could not close native symbol metadata\n", stderr);
        goto cleanup;
    }
    if (!vo4_release_linux_snapshots(*snapshots)) {
        *snapshots = NULL;
        goto cleanup;
    }
    *snapshots = NULL;
    if (rename(path, destination))
        goto cleanup;
    ok = 1;
cleanup:
    if (fd >= 0 && close(fd))
        fputs("could not close native executable output\n", stderr);
    if (*snapshots) {
        if (!vo4_release_linux_snapshots(*snapshots))
            ok = 0;
        *snapshots = NULL;
    }
    if (path) {
        if (!ok && unlink(path) && errno != ENOENT)
            fprintf(stderr, "could not remove temporary native executable '%s'\n", path);
        free(path);
    }
    if (!ok)
        fputs("native executable build failed\n", stderr);
    return ok;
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
        return vo4_build_linux_package(locked, update, target, disabled, build_executable,
                                       build_native_executable, validate_native_build);
    }
    const char **inputs = calloc((size_t)argc, sizeof(*inputs));
    const char **headers = calloc((size_t)argc, sizeof(*headers));
    const char **libraries = calloc((size_t)argc, sizeof(*libraries));
    LinuxNativeValidation native = {{headers, 0}, libraries, 0, NULL};
    Vo4Source *sources = NULL;
    Project project = {0};
    char *c_path = NULL, *exe_path = NULL;
    const char *destination = NULL;
    FILE *generated = NULL, *declarations = NULL, *symbols = NULL;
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
        else if (!strcmp(argv[i], "build") || !strcmp(argv[i], "update")) {
            fputs("package commands must be the first argument\n", stderr);
            goto cleanup;
        } else if (!strcmp(argv[i], "--c-header")) {
            if (++i == argc)
                goto usage;
            headers[native.headers.count++] = argv[i];
        } else if (!strcmp(argv[i], "--native-lib")) {
            if (++i == argc)
                goto usage;
            libraries[native.library_count++] = argv[i];
        } else if (argv[i][0] == '-')
            goto usage;
        else
            inputs[count++] = argv[i];
    }
    if (emit_only && count > 1 && has_extension(inputs[count - 1], ".c"))
        destination = inputs[--count];
    if (!count)
        goto usage;
    for (int i = 0; i < count; ++i)
        if (!has_extension(inputs[i], ".vo4"))
            goto usage;
    sources = calloc((size_t)count, sizeof(*sources));
    if (!sources) {
        fputs("could not allocate input list\n", stderr);
        goto cleanup;
    }
    for (int i = 0; i < count; ++i) {
        sources[i].path = realpath(inputs[i], NULL);
        sources[i].text = sources[i].path ? read_source(sources[i].path) : NULL;
        if (!sources[i].path || !sources[i].text) {
            fprintf(stderr, "%s: could not read source\n", inputs[i]);
            goto cleanup;
        }
    }
    project.root = strdup(sources[0].path);
    if (project.root) {
        char *end = strrchr(project.root, '/');
        if (end) {
            *end = 0;
            end = strrchr(project.root, '/');
            if (end)
                end[end == project.root ? 1 : 0] = 0;
        }
    }
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], "");
    generated = tmpfile();
    declarations = tmpfile();
    symbols = tmpfile();
    if (!project.root || !c_path || (!emit_only && !exe_path) ||
        !generated || !declarations || !symbols ||
        fcntl(fileno(generated), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(declarations), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(symbols), F_SETFD, FD_CLOEXEC)) {
        fputs("could not prepare compiler output\n", stderr);
        goto cleanup;
    }
    if (!destination)
        destination = c_path;
    if (vo4_generate_native_project_with_options(sources, (size_t)count, generated, !emit_only,
            load_module, &project, declarations, symbols,
            emit_only ? validate_native_emit :
                (native.headers.count || native.library_count ? validate_native_build : reject_native),
            (emit_only || native.headers.count || native.library_count) ? &native : NULL, disabled) &&
        save_generated(generated, destination) &&
        (emit_only || (native.snapshots
                           ? build_native_executable(destination, exe_path, &symbols, &native.snapshots)
                           : build_executable(destination, exe_path))))
        status = 0;
    goto cleanup;
usage:
    fputs("usage: vo4c [--emit-c] [--c-header path] [--native-lib path] [--no-weak-sets] [--no-weak-map-keys] source.vo4 [more.vo4 ...] [output.c]\n", stderr);
    status = 2;
cleanup:
    if (!vo4_release_linux_snapshots(native.snapshots))
        status = 1;
    if (generated)
        fclose(generated);
    if (declarations)
        fclose(declarations);
    if (symbols)
        fclose(symbols);
    if (sources)
        release_sources(sources, (size_t)count);
    while (project.loaded) {
        LoadedModule *next = project.loaded->next;
        release_sources(project.loaded->sources, project.loaded->count);
        free(project.loaded);
        project.loaded = next;
    }
    free(project.root);
    free(c_path);
    free(exe_path);
    free(libraries);
    free(headers);
    free(inputs);
    return status;
}
