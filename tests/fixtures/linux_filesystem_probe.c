#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

extern int ftruncate(int, off_t);

static int live_file = -1;
static int registered;
static int interrupted;
static int write_interrupted;

static int fault(const char *name) {
    const char *selected = getenv("VO4_FS_FAULT");
    return selected && !strcmp(selected, name);
}

static void check_file(void) {
    if (live_file >= 0) {
        fputs("filesystem descriptor leaked\n", stderr);
        _exit(97);
    }
}

static int probe_open(const char *path, int flags, ...) {
    va_list arguments;
    va_start(arguments, flags);
    int mode = va_arg(arguments, int);
    va_end(arguments);
    if (fault("open")) {
        errno = EACCES;
        return -1;
    }
    int file = open(path, flags, mode);
    if (file >= 0) {
        if (live_file >= 0) {
            fputs("unexpected concurrent filesystem descriptors\n", stderr);
            _exit(97);
        }
        live_file = file;
        if (!registered) {
            if (atexit(check_file))
                _exit(99);
            registered = 1;
        }
    }
    return file;
}

static ssize_t probe_read(int file, void *buffer, size_t count) {
    if (fault("read-close")) {
        errno = EIO;
        return -1;
    }
    if (fault("interrupted") && !interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (fault("short-read") && count > 1)
        count = 1;
    return read(file, buffer, count);
}

static ssize_t probe_write(int file, const void *buffer, size_t count) {
    if (fault("write-close")) {
        errno = EIO;
        return -1;
    }
    if (fault("interrupted-write") && !write_interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (fault("short-write") && count > 1)
        count = 1;
    if (fault("zero-write"))
        return 0;
    return write(file, buffer, count);
}

static int probe_fstat(int file, struct stat *info) {
    if (fault("type-close")) {
        errno = EIO;
        return -1;
    }
    return fstat(file, info);
}

static int probe_ftruncate(int file, off_t length) {
    if (fault("truncate")) {
        errno = EACCES;
        return -1;
    }
    return ftruncate(file, length);
}

static int probe_close(int file) {
    if (file != live_file) {
        fputs("unexpected filesystem close\n", stderr);
        _exit(97);
    }
    live_file = -1;
    int status = close(file);
    if (!status && (fault("close") || fault("read-close") ||
                    fault("write-close") || fault("type-close"))) {
        errno = EIO;
        return -1;
    }
    return status;
}

#define open probe_open
#define read probe_read
#define write probe_write
#define close probe_close
#define fstat probe_fstat
#define ftruncate probe_ftruncate
#ifdef VO4_FS_DIRECT_PROBE
#define main sample_main
#include "program.c"
#undef main

int main(void) {
    const char malformed[] = {(char)0xc0, (char)0xaf};
    const char nul[] = {'a', 0, 'b'};
    VoString paths[] = {{malformed, sizeof(malformed), 0}, {nul, sizeof(nul), 0}, {"", 0, 0}};
    VoNativeBuffer buffer = {0};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        VoString path = paths[i];
        VoFileResult results[] = {
            vo_file_read_text(path, 10).file, vo_file_write_text(path, (VoString){0}),
            vo_file_read_at(path, &buffer, 0), vo_file_write_at(path, &buffer, 0, 0),
            vo_file_create(path), vo_file_truncate(path, 0), vo_file_info(path)
        };
        for (size_t j = 0; j < sizeof(results) / sizeof(results[0]); ++j)
            if (!results[j].operation || strcmp(results[j].operation, "path") ||
                results[j].code != (unsigned long)(i ? EINVAL : EILSEQ))
                return 1;
    }
    return 0;
}
#else
#include "allocation_probe.c"
#endif
