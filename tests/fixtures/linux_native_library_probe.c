#define _XOPEN_SOURCE 700
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void *live[1024];
static unsigned attempts, fail_at;
static const char *failure;
static int tracked_fd = -1, interrupted;

static size_t free_slot(void) {
    size_t i = 0;
    while (i < sizeof(live) / sizeof(live[0]) && live[i])
        ++i;
    if (i == sizeof(live) / sizeof(live[0]))
        exit(98);
    return i;
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = malloc(size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_realloc(void *old, size_t size) {
    size_t slot = 0;
    if (old) {
        while (slot < sizeof(live) / sizeof(live[0]) && live[slot] != old)
            ++slot;
        if (slot == sizeof(live) / sizeof(live[0]))
            exit(98);
    } else {
        slot = free_slot();
    }
    if (++attempts == fail_at)
        return NULL;
    void *result = realloc(old, size);
    if (result)
        live[slot] = result;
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
    fputs("unknown or duplicate free\n", stderr);
    exit(98);
}

static int probe_open(const char *path, int flags) {
    if (!strcmp(failure, "open")) {
        errno = EACCES;
        return -1;
    }
    int fd = open(path, flags);
    if (fd >= 0) {
        if (tracked_fd >= 0)
            exit(98);
        tracked_fd = fd;
    }
    return fd;
}

static int probe_fstat(int fd, struct stat *info) {
    if (!strcmp(failure, "fstat") || !strcmp(failure, "fstat-close")) {
        errno = EIO;
        return -1;
    }
    return fstat(fd, info);
}

static ssize_t probe_read(int fd, void *buffer, size_t count) {
    if (!strcmp(failure, "read")) {
        errno = EIO;
        return -1;
    }
    if (!strcmp(failure, "eof"))
        return 0;
    if (!strcmp(failure, "eintr") && !interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (!strcmp(failure, "short") && count > 3)
        count = 3;
    return read(fd, buffer, count);
}

static int probe_close(int fd) {
    if (fd != tracked_fd)
        exit(98);
    tracked_fd = -1;
    int result = close(fd);
    if (!strcmp(failure, "close") || !strcmp(failure, "fstat-close")) {
        errno = EIO;
        return -1;
    }
    return result;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#include "native_symbols.c"
#include "native_archive.c"
#define open probe_open
#define fstat probe_fstat
#define read probe_read
#define close probe_close
#include "native_linux_libraries.c"
#undef close
#undef read
#undef fstat
#undef open
#undef free
#undef realloc
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc != 4)
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols || fputs("add 2 1\n", symbols) == EOF)
        return 2;
    const char *libraries[] = {argv[1]};
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    failure = argv[3];
    int ok = vo4_validate_linux_libraries(symbols, libraries, 1);
    if (fclose(symbols))
        return 2;
    if (tracked_fd >= 0) {
        fputs("native library descriptor leaked\n", stderr);
        return 98;
    }
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("native library validation leaked memory\n", stderr);
            return 98;
        }
    printf("%d %u\n", ok, attempts);
    return 0;
}
