#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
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

static FILE *probe_fopen(const char *path, const char *mode) {
    return fail_os_call() ? NULL : fopen(path, mode);
}

static char *probe_mkdtemp(char *path) {
    return fail_os_call() ? NULL : mkdtemp(path);
}

static int probe_chmod(const char *path, mode_t mode) {
    return fail_os_call() ? -1 : chmod(path, mode);
}

static int probe_renamex_np(const char *from, const char *to, unsigned int flags) {
    if (fail_os_call())
        return -1;
    if (getenv("VO4_PROBE_RENAME_COLLISION")) {
        if (mkdir(to, 0700))
            abort();
        struct stat info;
        if (stat(to, &info))
            abort();
        fprintf(stderr, "VO4_PROBE_COLLISION=%llu:%s\n",
                (unsigned long long)info.st_ino, to);
    }
    return renamex_np(from, to, flags);
}

static int probe_open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list arguments;
        va_start(arguments, flags);
        mode = (mode_t)va_arg(arguments, int);
        va_end(arguments);
    }
    return fail_os_call() ? -1 : open(path, flags, mode);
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

static int probe_asprintf(char **result, const char *format, ...) {
    if (++attempts == fail_at) {
        *result = NULL;
        errno = ENOMEM;
        return -1;
    }
    va_list arguments;
    va_start(arguments, format);
    int written = vasprintf(result, format, arguments);
    va_end(arguments);
    if (written >= 0)
        record_allocation(*result);
    return written;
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
#define asprintf probe_asprintf
#define free probe_free
#define open probe_open
#define fopen probe_fopen
#define mkdtemp probe_mkdtemp
#define chmod probe_chmod
#define renamex_np probe_renamex_np
#define mkstemps probe_mkstemps
#define fdopen probe_fdopen
#define tmpfile probe_tmpfile
#define fcntl probe_fcntl
#define main vo4_instrumented_main
#include "../../compiler/src/driver/cli/main_macos.c"
#include "../../compiler/src/driver/host/macos/package_macos.c"
#include "../../compiler/src/driver/host/macos/native_macos_image.c"
#include "../../compiler/src/driver/native/macho64/native_macho_dylib.c"
#undef main
#undef fcntl
#undef tmpfile
#undef fdopen
#undef mkstemps
#undef renamex_np
#undef chmod
#undef mkdtemp
#undef fopen
#undef open
#undef free
#undef asprintf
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
