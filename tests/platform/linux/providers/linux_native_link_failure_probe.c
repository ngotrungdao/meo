#define _GNU_SOURCE
#include "../../../../driver/common/native_units.h"
_Thread_local NativeUnits meo_link_units;
#include "host/linux/native_linux_libraries.h"
#include "native/elf64/native_linux_origin.h"
#include "target/target.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void *live[128];
static int fds[32], fd_count;
static unsigned allocations, opens, closes, reads, forks, waits, fail_at;
static const char *failure;
static FILE *memory_stream;
static char **memory_text;
static unsigned marks, provider_checks, dependency_checks, anchors, witnesses;

static void track_pointer(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (!live[i]) {
            live[i] = pointer;
            return;
        }
    exit(98);
}

static void track_fd(int fd) {
    if (fd < 0)
        return;
    if (fd_count == (int)(sizeof(fds) / sizeof(fds[0])))
        exit(98);
    fds[fd_count++] = fd;
}

static void *probe_malloc(size_t size) {
    if (++allocations == fail_at && !strcmp(failure, "allocation"))
        return NULL;
    void *result = malloc(size);
    track_pointer(result);
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++allocations == fail_at && !strcmp(failure, "allocation"))
        return NULL;
    void *result = calloc(count, size);
    track_pointer(result);
    return result;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i] == pointer) {
            live[i] = NULL;
            free(pointer);
            return;
        }
    fputs("unknown or duplicate native linking allocation\n", stderr);
    exit(98);
}

static FILE *probe_open_memstream(char **text, size_t *size) {
    if (++allocations == fail_at && !strcmp(failure, "allocation"))
        return NULL;
    if (memory_stream)
        exit(98);
    memory_stream = open_memstream(text, size);
    if (memory_stream)
        memory_text = text;
    return memory_stream;
}

static int probe_fclose(FILE *file) {
    if (file != memory_stream)
        return fclose(file);
    int status = fclose(file);
    track_pointer(*memory_text);
    memory_stream = NULL;
    memory_text = NULL;
    return status;
}

static int probe_mark(const unsigned char *data, size_t size, NativeSymbol *symbols,
                      const char *prefix, unsigned char **result, size_t *result_size) {
    ++marks;
    if (!strcmp(failure, "mark"))
        return 0;
    int ok = native_mark_linux_origins(data, size, symbols, prefix, result, result_size);
    if (ok)
        track_pointer(*result);
    return ok;
}

static int probe_verify_providers(const unsigned char *data, size_t size,
                                  const unsigned char *marker, size_t count) {
    ++provider_checks;
    if (!strcmp(failure, "providers"))
        return 0;
    return native_verify_linux_origins(data, size, marker, count);
}

static int probe_verify_dependencies(const unsigned char *data, size_t size,
                                     const char *const *required, size_t count) {
    ++dependency_checks;
    if (!strcmp(failure, "dependencies"))
        return 0;
    return native_verify_linux_needed(data, size, required, count);
}

static int probe_assembly(FILE *output, NativeSymbol *symbols, const char *prefix,
                          const unsigned char *marker, int witness) {
    if (witness)
        ++witnesses;
    else
        ++anchors;
    if (!strcmp(failure, witness ? "witness" : "anchor"))
        return 0;
    return native_write_linux_provider_assembly(output, symbols, prefix, marker, witness);
}

static const MeoTarget *probe_target(void) {
    static MeoTarget target;
    target = *meo_current_target();
    target.mark_static_providers = strcmp(failure, "missing-mark") ? probe_mark : NULL;
    target.verify_static_providers = strcmp(failure, "missing-providers") ? probe_verify_providers : NULL;
    target.verify_dynamic_dependencies = strcmp(failure, "missing-dependencies") ? probe_verify_dependencies : NULL;
    target.write_provider_assembly = strcmp(failure, "missing-assembly") ? probe_assembly : NULL;
    return &target;
}

static int probe_seal(const unsigned char *data, size_t size) {
    int fd = meo_seal_linux_buffer(data, size);
    track_fd(fd);
    return fd;
}

static int probe_open(const char *path, int flags, ...) {
    if (++opens == fail_at && !strcmp(failure, "open")) {
        errno = EIO;
        return -1;
    }
    int fd;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        int mode = va_arg(args, int);
        va_end(args);
        fd = open(path, flags, mode);
    } else {
        fd = open(path, flags);
    }
    track_fd(fd);
    return fd;
}

static int probe_close(int fd) {
    int index = 0;
    while (index < fd_count && fds[index] != fd)
        ++index;
    if (index == fd_count)
        exit(98);
    fds[index] = fds[--fd_count];
    int result = close(fd);
    if (++closes == fail_at && !strcmp(failure, "close")) {
        errno = EIO;
        return -1;
    }
    return result;
}

static ssize_t probe_read(int fd, void *buffer, size_t count) {
    if (++reads == fail_at && !strcmp(failure, "read")) {
        errno = EIO;
        return -1;
    }
    return read(fd, buffer, count);
}

static pid_t probe_fork(void) {
    if (++forks == fail_at && !strcmp(failure, "fork")) {
        errno = EAGAIN;
        return -1;
    }
    return fork();
}

static pid_t probe_waitpid(pid_t pid, int *status, int options) {
    if (++waits == fail_at && !strcmp(failure, "wait")) {
        errno = EIO;
        return -1;
    }
    return waitpid(pid, status, options);
}

static int probe_mkdir(const char *path, mode_t mode) {
    if (!strcmp(failure, "mkdir")) {
        errno = EIO;
        return -1;
    }
    return mkdir(path, mode);
}

static int probe_symlink(const char *target, const char *path) {
    if (!strcmp(failure, "symlink")) {
        errno = EIO;
        return -1;
    }
    return symlink(target, path);
}

static int probe_unlink(const char *path) {
    int status = unlink(path);
    if (!status && !strcmp(failure, "unlink-shared") && strstr(path, "/shared/")) {
        errno = EIO;
        return -1;
    }
    return status;
}

static int probe_rmdir(const char *path) {
    int status = rmdir(path);
    size_t length = strlen(path);
    if (!status && !strcmp(failure, "rmdir-shared") && length >= 7 &&
        !strcmp(path + length - 7, "/shared")) {
        errno = EIO;
        return -1;
    }
    return status;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define open_memstream probe_open_memstream
#define fclose probe_fclose
#define meo_current_target probe_target
#define meo_seal_linux_buffer probe_seal
#define open probe_open
#define close probe_close
#define read probe_read
#define fork probe_fork
#define waitpid probe_waitpid
#define mkdir probe_mkdir
#define symlink probe_symlink
#define unlink probe_unlink
#define rmdir probe_rmdir
#include "host/linux/native_linux_link.c"
#undef rmdir
#undef unlink
#undef symlink
#undef mkdir
#undef waitpid
#undef fork
#undef read
#undef close
#undef open
#undef meo_seal_linux_buffer
#undef meo_current_target
#undef fclose
#undef open_memstream
#undef free
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc != 6 && (argc != 7 || strcmp(argv[6], "library")))
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols || fputs("add 2 1\n", symbols) == EOF)
        return 2;
    const char *libraries[] = {argv[2]};
    LinuxNativeSnapshots *snapshots = NULL;
    if (!meo_stage_linux_libraries(symbols, libraries, 1, &snapshots))
        return 2;
    failure = argv[4];
    fail_at = (unsigned)strtoul(argv[5], NULL, 10);
    int ok = argc == 7
        ? meo_link_linux_native_library(argv[1], argv[3], symbols, snapshots,
                                        "-Wl,-soname=libfailure.so")
        : meo_link_linux_native(argv[1], argv[3], symbols, snapshots);
    /* A backend that needs strict-link probing writes an extra witness object. */
    if (ok && (marks != 1 || provider_checks != 1 || dependency_checks != 1 ||
               anchors != 1 || witnesses < 1 || witnesses > 2)) {
        fprintf(stderr, "native target callback counts: marks=%u providers=%u dependencies=%u anchors=%u witnesses=%u\n",
                marks, provider_checks, dependency_checks, anchors, witnesses);
        return 98;
    }
    int released = meo_release_linux_snapshots(snapshots);
    int closed = fclose(symbols);
    if (!released || closed)
        return 2;
    if (fd_count || memory_stream)
        return 98;
    if (waitpid(-1, NULL, WNOHANG) != -1 || errno != ECHILD) {
        fputs("native linking backend was not reaped\n", stderr);
        return 98;
    }
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i])
            return 98;
    if (unlink(argv[3]) && errno != ENOENT)
        return 2;
    printf("%d %u %u %u %u %u %u\n", ok, allocations, opens, closes, reads, forks, waits);
    return 0;
}
