#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void *live[64];
static unsigned attempts, fail_at;
static unsigned os_attempts, os_fail_at;

static int fail_os_call(void) {
    if (++os_attempts != os_fail_at)
        return 0;
    errno = EIO;
    return 1;
}

static int probe_mkstemps(char *path, int suffix) {
    return fail_os_call() ? -1 : mkstemps(path, suffix);
}

static FILE *probe_fdopen(int fd, const char *mode) {
    return fail_os_call() ? NULL : fdopen(fd, mode);
}

static FILE *probe_tmpfile(void) {
    return fail_os_call() ? NULL : tmpfile();
}

static int probe_fcntl(int fd, int command, ...) {
    if (fail_os_call())
        return -1;
    if (command == F_GETFD)
        return fcntl(fd, command);
    va_list arguments;
    va_start(arguments, command);
    int value = va_arg(arguments, int);
    va_end(arguments);
    return fcntl(fd, command, value);
}

static void *record_allocation(void *pointer) {
    if (!pointer)
        return NULL;
    for (size_t i = 0; i < sizeof(live) / sizeof(*live); ++i) {
        if (!live[i]) {
            live[i] = pointer;
            return pointer;
        }
    }
    abort();
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at) {
        errno = ENOMEM;
        return NULL;
    }
    return record_allocation(malloc(size));
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at) {
        errno = ENOMEM;
        return NULL;
    }
    return record_allocation(calloc(count, size));
}

static void probe_free(void *pointer) {
    for (size_t i = 0; pointer && i < sizeof(live) / sizeof(*live); ++i) {
        if (live[i] == pointer) {
            live[i] = NULL;
            break;
        }
    }
    free(pointer);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define mkstemps probe_mkstemps
#define fdopen probe_fdopen
#define tmpfile probe_tmpfile
#define fcntl probe_fcntl
#define main vo4_instrumented_main
#include "../../compiler/src/driver/cli/main_macos.c"
#include "../../compiler/src/driver/host/macos/package_macos.c"
#undef main
#undef fcntl
#undef tmpfile
#undef fdopen
#undef mkstemps
#undef free
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    const char *failure = getenv("VO4_PROBE_FAIL_AT");
    if (failure)
        fail_at = (unsigned)strtoul(failure, NULL, 10);
    failure = getenv("VO4_PROBE_OS_FAIL_AT");
    if (failure)
        os_fail_at = (unsigned)strtoul(failure, NULL, 10);
    int descriptors = 0;
    for (int fd = 3; fd < 1024; ++fd)
        if (fcntl(fd, F_GETFD) >= 0)
            ++descriptors;
    int status = vo4_instrumented_main(argc, argv);
    for (int fd = 3; fd < 1024; ++fd)
        if (fcntl(fd, F_GETFD) >= 0)
            --descriptors;
    if (descriptors) {
        fputs("macOS driver leaked a descriptor\n", stderr);
        return 98;
    }
    for (size_t i = 0; i < sizeof(live) / sizeof(*live); ++i) {
        if (live[i]) {
            fputs("macOS driver leaked an allocation\n", stderr);
            return 98;
        }
    }
    fprintf(stderr, "VO4_PROBE_ALLOCATIONS=%u VO4_PROBE_OS_CALLS=%u\n", attempts, os_attempts);
    return status;
}
