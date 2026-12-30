#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/stat.h>
#include <unistd.h>

static void *live[512];
static char stages[32][PATH_MAX];
static size_t stage_count;
static unsigned attempts, fail_at;
static unsigned os_attempts, os_fail_at;
static int cancel_staging, cancel_writer = -1;
static unsigned stub_creations;

static int fail_os_call_at(const char *file, int line) {
    if (++os_attempts != os_fail_at)
        return 0;
    fprintf(stderr, "MEO_PROBE_INJECTED_IO=%u %s:%d\n", os_attempts, file, line);
    errno = EIO;
    return 1;
}
#define fail_os_call() fail_os_call_at(__FILE__, __LINE__)

static int probe_mkstemps(char *path, int suffix) {
    return fail_os_call() ? -1 : mkstemps(path, suffix);
}

static int probe_mkstemp(char *path) {
    return fail_os_call() ? -1 : mkstemp(path);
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
    if (fail_os_call() || !mkdtemp(path))
        return NULL;
    if (stage_count == sizeof(stages) / sizeof(*stages) || strlen(path) >= sizeof(stages[0]))
        abort();
    strcpy(stages[stage_count++], path);
    return path;
}

static int probe_chmod(const char *path, mode_t mode) {
    return fail_os_call() ? -1 : chmod(path, mode);
}

static int probe_renamex_np(const char *from, const char *to, unsigned int flags) {
    if (fail_os_call())
        return -1;
    if (getenv("MEO_PROBE_RENAME_COLLISION")) {
        if (mkdir(to, 0700))
            abort();
        struct stat info;
        if (stat(to, &info))
            abort();
        fprintf(stderr, "MEO_PROBE_COLLISION=%llu:%s\n",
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
    int fd = fail_os_call() ? -1 : open(path, flags, mode);
    if (cancel_staging && fd >= 0 && (flags & O_CREAT)) {
        size_t n = strlen(path);
        /* libSystem is staged first. Interrupt the following framework
           while both named stubs and their read descriptors are live. */
        if (n >= 4 && !strcmp(path + n - 4, ".tbd") && ++stub_creations == 2)
            cancel_writer = fd;
    }
    return fd;
}

/* Report a delayed close error only after actually releasing the handle.
   A retry could close a different file that reused that descriptor. */
static int probe_archive_close(int fd) {
    int result = close(fd);
    return fail_os_call() ? -1 : result;
}

static int probe_archive_unlink(const char *path) {
    size_t size = strlen(path);
    /* Fault the pre-write unlink. Always allow cleanup of named SDK stubs. */
    if (size >= 2 && !strcmp(path + size - 2, ".o") && fail_os_call())
        return -1;
    return unlink(path);
}

static int probe_member_open(int directory, const char *path, int flags) {
    return fail_os_call() ? -1 : openat(directory, path, flags);
}

static ssize_t probe_library_read(int fd, void *data, size_t size) {
    return fail_os_call() ? -1 : read(fd, data, size);
}

static ssize_t probe_stage_write(int fd, const void *data, size_t size) {
    if (fail_os_call()) return -1;
    if (fd != cancel_writer || size < 2)
        return write(fd, data, size);
    ssize_t written = write(fd, data, size / 2);
    if (written > 0) {
        cancel_writer = -1;
        if (raise(SIGTERM)) abort();
        fputs("MEO_PROBE_INTERRUPTED_FRAMEWORK_WRITE\n", stderr);
    }
    return written;
}

static int probe_fcntl(int fd, int command, ...) {
    if (fail_os_call())
        return -1;
    if (command == F_GETFD || command == F_GETFL)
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

static void *probe_realloc(void *pointer, size_t size) {
    if (++attempts == fail_at) {
        errno = ENOMEM;
        return NULL;
    }
    if (!pointer)
        return record_allocation(realloc(NULL, size));
    size_t slot = 0;
    while (slot < sizeof(live) / sizeof(*live) && live[slot] != pointer)
        ++slot;
    if (slot == sizeof(live) / sizeof(*live))
        abort();
    void *grown = realloc(pointer, size);
    if (grown)
        live[slot] = grown;
    return grown;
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
#define realloc probe_realloc
#define asprintf probe_asprintf
#define free probe_free
#define open probe_open
#define fopen probe_fopen
#define mkdtemp probe_mkdtemp
#define chmod probe_chmod
#define renamex_np probe_renamex_np
#define mkstemps probe_mkstemps
#define mkstemp probe_mkstemp
#define fdopen probe_fdopen
#define tmpfile probe_tmpfile
#define fcntl probe_fcntl
#define main meo_instrumented_main
#include "../../../../driver/cli/main_macos.c"
#include "../../../../driver/host/macos/package_macos.c"
#include "../../../../driver/host/macos/native_macos_image.c"
#define close probe_archive_close
#define fstat(...) (fail_os_call() ? -1 : fstat(__VA_ARGS__))
#define fstatat(...) (fail_os_call() ? -1 : fstatat(__VA_ARGS__))
#define openat probe_member_open
#define read probe_library_read
#include "../../../../driver/host/macos/native_macos_libraries.c"
#undef read
#undef openat
#undef fstatat
#undef fstat
#undef close
#include "../../../../driver/host/macos/native_macos_static.c"
#define close probe_archive_close
#define fstat(...) (fail_os_call() ? -1 : fstat(__VA_ARGS__))
#define lstat(...) (fail_os_call() ? -1 : lstat(__VA_ARGS__))
#define pread(...) (fail_os_call() ? -1 : pread(__VA_ARGS__))
#define kqueue() (fail_os_call() ? -1 : kqueue())
#define kevent(...) (fail_os_call() ? -1 : kevent(__VA_ARGS__))
#define unlink probe_archive_unlink
#define write probe_stage_write
#include "../../../../driver/host/macos/native_macos_link.c"
#undef write
#undef unlink
#undef kevent
#undef kqueue
#undef pread
#undef lstat
#undef fstat
#undef close
#include "../../../../driver/native/macho64/native_macho_dylib.c"
#include "../../../../driver/native/macho64/native_macho_archive.c"
#undef main
#undef fcntl
/* Streamed objects are freed by the link planner. Track their buffers in
   the same ledger without injecting fcntl failures after fork. */
#include "../../../../driver/host/macos/native_macos_stream.c"
#undef tmpfile
#undef fdopen
#undef mkstemp
#undef mkstemps
#undef renamex_np
#undef chmod
#undef mkdtemp
#undef fopen
#undef open
#undef free
#undef asprintf
#undef realloc
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    const char *failure = getenv("MEO_PROBE_FAIL_AT");
    if (failure)
        fail_at = (unsigned)strtoul(failure, NULL, 10);
    failure = getenv("MEO_PROBE_OS_FAIL_AT");
    if (failure)
        os_fail_at = (unsigned)strtoul(failure, NULL, 10);
    cancel_staging = getenv("MEO_PROBE_CANCEL_STAGING") != NULL;
    const int signals[] = {SIGTERM, SIGINT, SIGHUP, SIGQUIT};
    struct sigaction original[sizeof signals / sizeof *signals];
    sigset_t previous_mask, current_mask;
    if (sigprocmask(SIG_SETMASK, NULL, &previous_mask)) return 98;
    for (size_t i = 0; i < sizeof signals / sizeof *signals; ++i)
        if (sigaction(signals[i], NULL, &original[i])) return 98;
    int descriptors[1024];
    for (int fd = 3; fd < 1024; ++fd)
        descriptors[fd] = fcntl(fd, F_GETFD);
    int status = meo_instrumented_main(argc, argv);
    if (sigprocmask(SIG_SETMASK, NULL, &current_mask)) return 98;
    for (size_t i = 0; i < sizeof signals / sizeof *signals; ++i) {
        struct sigaction current;
        if (sigaction(signals[i], NULL, &current) || current.sa_handler != original[i].sa_handler ||
            sigismember(&current_mask, signals[i]) != sigismember(&previous_mask, signals[i])) {
            fprintf(stderr, "macOS driver changed signal %d disposition or mask\n", signals[i]);
            return 98;
        }
    }
    for (int fd = 3; fd < 1024; ++fd)
        if (fcntl(fd, F_GETFD) != descriptors[fd]) {
            fprintf(stderr, "macOS driver leaked or changed descriptor %d\n", fd);
            return 98;
        }
    for (size_t i = 0; i < stage_count; ++i) {
        struct stat info;
        if (lstat(stages[i], &info) == 0 || errno != ENOENT) {
            fprintf(stderr, "macOS driver left staging directory %s\n", stages[i]);
            return 98;
        }
    }
    for (size_t i = 0; i < sizeof(live) / sizeof(*live); ++i) {
        if (live[i]) {
            fputs("macOS driver leaked an allocation\n", stderr);
            return 98;
        }
    }
    fprintf(stderr, "MEO_PROBE_ALLOCATIONS=%u MEO_PROBE_OS_CALLS=%u\n", attempts, os_attempts);
    return status;
}
