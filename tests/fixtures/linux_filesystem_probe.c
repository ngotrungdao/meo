/* Include the POSIX signal declarations used by the embedded release reporter
   before any system header selects the strict C99 feature set. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <dirent.h>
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
extern int mkstemp(char *);
extern long syscall(long, ...);

static int live_file = -1;
static DIR *live_directory;
static int registered;
static int interrupted;
static int write_interrupted;
static unsigned directory_reads;

static int fault(const char *name) {
    const char *selected = getenv("VO4_FS_FAULT");
    return selected && !strcmp(selected, name);
}

static void check_file(void) {
    if (live_file >= 0 || live_directory) {
        fputs("filesystem descriptor leaked\n", stderr);
        _exit(97);
    }
}

static void register_checks(void) {
    if (!registered) {
        if (atexit(check_file))
            _exit(99);
        registered = 1;
    }
}

static void track_file(int file) {
    if (live_file >= 0) {
        fputs("unexpected concurrent filesystem descriptors\n", stderr);
        _exit(97);
    }
    live_file = file;
    register_checks();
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
    if (file >= 0)
        track_file(file);
    return file;
}

static int probe_mkstemp(char *pattern) {
    if (fault("save-open")) {
        errno = EACCES;
        return -1;
    }
    int file = mkstemp(pattern);
    if (file >= 0)
        track_file(file);
    return file;
}

static int probe_rename(const char *source, const char *destination) {
    if (fault("save-rename") || fault("save-rename-close") || fault("save-rename-cleanup")) {
        errno = EIO;
        return -1;
    }
    return rename(source, destination);
}

static long probe_syscall(long number, ...) {
    va_list arguments;
    va_start(arguments, number);
    int from_dir = va_arg(arguments, int);
    const char *source = va_arg(arguments, const char *);
    int to_dir = va_arg(arguments, int);
    const char *destination = va_arg(arguments, const char *);
    unsigned flags = va_arg(arguments, unsigned);
    va_end(arguments);
    if (fault("rename-unsupported")) {
        errno = ENOSYS;
        return -1;
    }
    return syscall(number, from_dir, source, to_dir, destination, flags);
}

static int probe_unlink(const char *path) {
    if (fault("save-rename-cleanup") && strstr(path, ".vo4save-")) {
        errno = EACCES;
        return -1;
    }
    return unlink(path);
}

static DIR *probe_opendir(const char *path) {
    if (fault("list-open")) {
        errno = EACCES;
        return NULL;
    }
    DIR *directory = opendir(path);
    if (directory) {
        if (live_directory) {
            fputs("unexpected concurrent directory handles\n", stderr);
            _exit(97);
        }
        live_directory = directory;
        register_checks();
    }
    return directory;
}

static struct dirent *probe_readdir(DIR *directory) {
    if ((fault("list-next") || fault("list-next-close")) && directory_reads++ >= 3) {
        errno = EIO;
        return NULL;
    }
    return readdir(directory);
}

static int probe_closedir(DIR *directory) {
    if (directory != live_directory) {
        fputs("unexpected directory close\n", stderr);
        _exit(97);
    }
    live_directory = NULL;
    int status = closedir(directory);
    if (!status && (fault("list-close") || fault("list-next-close"))) {
        errno = EIO;
        return -1;
    }
    return status;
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
                    fault("write-close") || fault("type-close") || fault("save-rename-close"))) {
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
#define mkstemp probe_mkstemp
#define rename probe_rename
#define syscall probe_syscall
#define unlink probe_unlink
#define opendir probe_opendir
#define readdir probe_readdir
#define closedir probe_closedir
#ifdef VO4_FS_DIRECT_PROBE
#define main sample_main
#include "program.c"
#undef main

int main(void) {
    const char malformed[] = {(char)0xc0, (char)0xaf};
    const char nul[] = {'a', 0, 'b'};
    VoString paths[] = {{malformed, sizeof(malformed), 0}, {nul, sizeof(nul), 0}, {"", 0, 0}};
    VoNativeBuffer buffer = {0};
    VoEmbeddedList names = {0};
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        VoString path = paths[i];
        VoFileResult results[] = {
            vo_file_read_text(path, 10).file, vo_file_write_text(path, (VoString){0}),
            vo_file_read_at(path, &buffer, 0), vo_file_write_at(path, &buffer, 0, 0),
            vo_file_create(path), vo_file_truncate(path, 0), vo_file_info(path),
            vo_file_save_text(path, (VoString){0}), vo_directory_create(path),
            vo_path_remove(path, 0), vo_path_remove(path, 1),
            vo_path_rename(path, vo_string_literal("destination")),
            vo_path_rename(vo_string_literal("source"), path),
            vo_directory_list(path, &names, 1, 1)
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
