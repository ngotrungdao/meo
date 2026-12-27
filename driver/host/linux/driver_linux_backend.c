#define _XOPEN_SOURCE 700
#include "driver_linux_backend.h"
#include "unit_arguments.h"
#include "native_linux_link.h"
#include "../../toolchain/clang_linux.h"
#include "../../target/target.h"
#include "../../native/elf64/native_elf_machine.h"
#include "../../native/elf64/native_linux_shared.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static char *temporary_path(const char *destination, int *fd) {
    size_t length = strlen(destination);
    static const char suffix[] = ".meo-XXXXXX";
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

static int matches_android_interpreter(FILE *file, const unsigned char header[64]) {
    static const char interpreter[] = "/system/bin/linker64";
    struct stat info;
    if (header[6] != 1 || fstat(fileno(file), &info) || info.st_size < 0 ||
        native_u16(header + 52) < 64)
        return 0;
    uint64_t size = (uint64_t)info.st_size, offset = native_u64(header + 32);
    uint16_t stride = native_u16(header + 54), count = native_u16(header + 56);
    if (stride < 56 || !count || offset > size || (uint64_t)count > (size - offset) / stride)
        return 0;
    unsigned matches = 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char program[56];
        uint64_t position = offset + (uint64_t)i * stride;
        if (fseeko(file, (off_t)position, SEEK_SET) || fread(program, 1, sizeof(program), file) != sizeof(program))
            return 0;
        if (native_u32(program) != 3)
            continue;
        uint64_t start = native_u64(program + 8), length = native_u64(program + 32);
        char value[sizeof(interpreter)];
        if (++matches != 1 || length != sizeof(interpreter) || start > size ||
            length > size - start || fseeko(file, (off_t)start, SEEK_SET) ||
            fread(value, 1, sizeof(value), file) != sizeof(value) ||
            memcmp(value, interpreter, sizeof(value)))
            return 0;
    }
    return matches == 1;
}

static int matches_target_executable(const char *path, const MeoTarget *target) {
    MeoTargetArchitecture architecture = target->architecture;
    if (architecture != MEO_TARGET_ARM64 && architecture != MEO_TARGET_X86_64)
        return 0;
    unsigned char header[64];
    FILE *file = fopen(path, "rb");
    if (!file)
        return 0;
    size_t header_size = target->os == MEO_TARGET_ANDROID ? sizeof(header) : 20;
    int ok = fread(header, 1, header_size, file) == header_size &&
             !memcmp(header, "\177ELF", 4) && header[4] == 2 && header[5] == 1 &&
             (native_u16(header + 16) == 2 || native_u16(header + 16) == 3) &&
             native_u16(header + 18) == (architecture == MEO_TARGET_ARM64
                                         ? MEO_ELF_AARCH64 : MEO_ELF_X86_64);
    if (ok && target->os == MEO_TARGET_ANDROID)
        ok = matches_android_interpreter(file, header);
    if (fclose(file))
        ok = 0;
    return ok;
}

static int isolate_library_symbols(const char *path, const char *header_path, const char *soname, unsigned machine) {
    int fd = open(path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    struct stat info;
    unsigned char *data = MAP_FAILED;
    NativeSymbol *exports = NULL;
    FILE *header = fopen(header_path, "rb");
    int ok = 0;
    if (!header || !native_read_library_exports(header, &exports) ||
        fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 64 ||
        (uint64_t)info.st_size > SIZE_MAX)
        goto cleanup;
    size_t size = (size_t)info.st_size;
    data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED)
        goto cleanup;
    if (native_isolate_linux_shared_symbols(data, size, exports, soname, machine) &&
        !msync(data, size, MS_SYNC))
        ok = 1;
cleanup:
    if (data != MAP_FAILED && munmap(data, (size_t)info.st_size))
        ok = 0;
    if (fd >= 0 && close(fd))
        ok = 0;
    if (header && fclose(header))
        ok = 0;
    native_free_symbols(exports);
    if (!ok)
        fputs("cannot isolate shared library symbols\n", stderr);
    return ok;
}

int driver_linux_build_library(const char *source, const char *destination, const char *header_path,
                               FILE *symbols, LinuxNativeSnapshots *snapshots) {
    MeoLinuxClangToolchain toolchain = meo_linux_clang_toolchain();
    const MeoTarget *target = meo_current_target();
    const char *basename = strrchr(destination, '/');
    basename = basename ? basename + 1 : destination;
    size_t basename_length = strlen(basename);
    static const char soname_prefix[] = "-Wl,-soname=";
    if (!basename_length || basename_length > SIZE_MAX - sizeof(soname_prefix)) {
        fputs("invalid shared library name\n", stderr);
        return 0;
    }
    char *soname = malloc(sizeof(soname_prefix) + basename_length);
    if (!soname) {
        fputs("cannot allocate shared library name\n", stderr);
        return 0;
    }
    memcpy(soname, soname_prefix, sizeof(soname_prefix) - 1);
    memcpy(soname + sizeof(soname_prefix) - 1, basename, basename_length + 1);
    char *arguments[14] = {(char *)toolchain.executable, "-fuse-ld=lld",
                           (char *)toolchain.c_standard, "-shared", "-fPIC",
                           "-DMEO_LIBRARY_RUNTIME", "-o",
                           (char *)destination, (char *)source};
    unsigned argument_count = 9;
    arguments[argument_count++] = soname;
    /* Like the checked native library path, reject missing definitions
       before publishing a units-only DSO. ELF otherwise defers them. */
    if (target->os == MEO_TARGET_LINUX && meo_link_units.count)
        arguments[argument_count++] = "-Wl,-z,defs";
    if (target->os != MEO_TARGET_ANDROID)
        arguments[argument_count++] = "-lpthread";
    arguments[argument_count++] = "-lm";
    arguments[argument_count] = NULL;
    if (snapshots) {
        if (!meo_link_linux_native_library(source, destination, symbols, snapshots, soname)) {
            free(soname);
            return 0;
        }
    } else {
        char **args = unit_arguments(arguments);
        if (!args) { free(soname); return 0; }
        pid_t child = fork();
        if (child && args != arguments) free(args);
        if (child < 0) {
            fprintf(stderr, "cannot start C backend: %s\n", strerror(errno));
            free(soname);
            return 0;
        }
        if (!child) {
            execvp(toolchain.executable, args);
            fprintf(stderr, "could not start Clang '%s': %s\n", toolchain.executable, strerror(errno));
            _exit(127);
        }
        int status;
        pid_t waited;
        do {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status)) {
            fputs("C backend failed to build the shared library\n", stderr);
            free(soname);
            return 0;
        }
    }
    free(soname);
    unsigned char header[20];
    FILE *file = fopen(destination, "rb");
    int ok = (target->architecture == MEO_TARGET_ARM64 || target->architecture == MEO_TARGET_X86_64) &&
             file && fread(header, 1, sizeof(header), file) == sizeof(header) &&
             !memcmp(header, "\177ELF", 4) && header[4] == 2 && header[5] == 1 &&
             native_u16(header + 16) == 3 &&
             native_u16(header + 18) == (target->architecture == MEO_TARGET_ARM64
                                        ? MEO_ELF_AARCH64 : MEO_ELF_X86_64);
    if (file && fclose(file))
        ok = 0;
    if (!ok)
        fprintf(stderr, "C backend did not produce a %s shared library\n", target->description);
    return ok && isolate_library_symbols(destination, header_path, basename,
        target->architecture == MEO_TARGET_ARM64 ? MEO_ELF_AARCH64 : MEO_ELF_X86_64);
}

int driver_linux_save_source_output(void *context, FILE *generated) {
    LinuxSourceOutput *output = context;
    return driver_linux_save_generated(generated, output->destination);
}

int driver_linux_link_source_output(void *context) {
    LinuxSourceOutput *output = context;
    return output->native->snapshots
        ? driver_linux_build_native_executable(output->destination, output->executable,
                                              output->symbols, &output->native->snapshots,
                                              MEO_BUILD_PROFILE_NORMAL)
        : driver_linux_build_executable(output->destination, output->executable,
                                        MEO_BUILD_PROFILE_NORMAL);
}

int driver_linux_save_generated(FILE *generated, const char *destination) {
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

int driver_linux_build_executable(const char *source, const char *destination,
                                  MeoBuildProfile profile) {
    int fd = -1, status, ok = 0;
    char *path = temporary_path(destination, &fd);
    MeoLinuxClangToolchain toolchain = meo_linux_clang_toolchain();
    const char *backend = toolchain.executable;
    MeoLinuxClangCommand command = meo_linux_clang_executable_command_profile(&toolchain, source,
                                                                              path, profile);
    if (!path)
        goto cleanup;
    if (fchmod(fd, output_mode(0777))) {
        close(fd);
        goto cleanup;
    }
    if (close(fd))
        goto cleanup;
    char **args = unit_arguments(command.arguments);
    if (!args) goto cleanup;
    pid_t child = fork();
    if (child && args != command.arguments) free(args);
    if (child < 0)
        goto cleanup;
    if (!child) {
        execvp(backend, args);
        fprintf(stderr, "could not start Clang '%s': %s\n", backend, strerror(errno));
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
        fputs("Clang did not produce an executable\n", stderr);
        goto cleanup;
    }
    const MeoTarget *target = meo_current_target();
    if (!matches_target_executable(path, target)) {
        fprintf(stderr, "C backend did not produce %s %s executable\n",
                target->os == MEO_TARGET_ANDROID ? "an" : "a", target->description);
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
        fputs("Clang failed to build the executable; generated C was retained\n", stderr);
    return ok;
}

int driver_linux_build_native_executable(const char *source, const char *destination, FILE **symbols,
                                          LinuxNativeSnapshots **snapshots, MeoBuildProfile profile) {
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
    if (!meo_link_linux_native_profile(source, path, *symbols, *snapshots, profile))
        goto cleanup;
    const MeoTarget *target = meo_current_target();
    if (target->os == MEO_TARGET_ANDROID && !matches_target_executable(path, target)) {
        fprintf(stderr, "C backend did not produce an %s executable\n", target->description);
        goto cleanup;
    }
    int closed = fclose(*symbols);
    *symbols = NULL;
    if (closed) {
        fputs("could not close native symbol metadata\n", stderr);
        goto cleanup;
    }
    if (!meo_release_linux_snapshots(*snapshots)) {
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
        if (!meo_release_linux_snapshots(*snapshots))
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
