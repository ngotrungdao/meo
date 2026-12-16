#define main header_probe_main
#include "linux_native_header_probe.c"
#undef main
#include <stdarg.h>

static unsigned os_attempts, os_fail_at;
static char snapshot_directory[sizeof("/tmp/vo4-native-XXXXXX")];

static int fail_os_call(void) {
    if (++os_attempts != os_fail_at)
        return 0;
    errno = EIO;
    return 1;
}

static char *probe_mkdtemp(char *path) {
    if (fail_os_call())
        return NULL;
    char *result = mkdtemp(path);
    if (result)
        snprintf(snapshot_directory, sizeof(snapshot_directory), "%s", result);
    return result;
}

static int probe_open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) {
        va_list args;
        va_start(args, flags);
        mode = (mode_t)va_arg(args, int);
        va_end(args);
    }
    return fail_os_call() ? -1 : open(path, flags, mode);
}

static int probe_openat(int fd, const char *path, int flags, mode_t mode) {
    return fail_os_call() ? -1 : openat(fd, path, flags, mode);
}

static int probe_fchmod(int fd, mode_t mode) {
    return fail_os_call() ? -1 : fchmod(fd, mode);
}

static int probe_fstat(int fd, struct stat *info) {
    return fail_os_call() ? -1 : fstat(fd, info);
}

static int probe_unlinkat(int fd, const char *path, int flags) {
    return fail_os_call() ? -1 : unlinkat(fd, path, flags);
}

static int probe_rmdir(const char *path) {
    return fail_os_call() ? -1 : rmdir(path);
}

static ssize_t probe_write(int fd, const void *data, size_t size) {
    return fail_os_call() ? -1 : write(fd, data, size);
}

static int probe_close(int fd) {
    int result = close(fd);
    return fail_os_call() ? -1 : result;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define mkdtemp probe_mkdtemp
#define open probe_open
#define openat probe_openat
#define fchmod probe_fchmod
#define fstat probe_fstat
#define unlinkat probe_unlinkat
#define rmdir probe_rmdir
#define write probe_write
#define close probe_close
#include "host/macos/native_macos_libraries.c"
#include "native/macho64/native_macho_archive.c"
#undef close
#undef write
#undef rmdir
#undef unlinkat
#undef fstat
#undef fchmod
#undef openat
#undef open
#undef mkdtemp
#undef free
#undef realloc
#undef calloc
#undef malloc
#include "native/macho64/native_macho_dylib.c"

int main(int argc, char **argv) {
    if (argc != 5)
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols)
        return 2;
    fputs("add 2 1\n", symbols);
    const char *libraries[] = {argv[1]};
    unsigned descriptors = 0;
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            ++descriptors;
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    os_fail_at = (unsigned)strtoul(argv[4], NULL, 10);
    MacNativeSnapshots *snapshots = NULL;
    int ok = validate_libraries(symbols, libraries, 1, atoi(argv[3]) ? &snapshots : NULL, 0);
    if (ok && snapshots) {
        int snapshot = vo4_macos_snapshot_fd(snapshots, 0);
        int flags = fcntl(snapshot, F_GETFL);
        struct stat info;
        if (flags < 0 || (flags & O_ACCMODE) != O_RDONLY || fstat(snapshot, &info) ||
            info.st_nlink || write(snapshot, "x", 1) != -1 || errno != EBADF) {
            fputs("native library snapshot is not unlinked and read-only\n", stderr);
            return 98;
        }
    }
    if (!vo4_release_macos_snapshots(snapshots)) {
        if (!os_fail_at)
            return 2;
        ok = 0;
    }
    struct stat remaining;
    if (*snapshot_directory &&
        (!lstat(snapshot_directory, &remaining) || errno != ENOENT)) {
        fputs("native library snapshot directory was not removed\n", stderr);
        return 98;
    }
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            --descriptors;
    if (descriptors) {
        fputs("native library validation leaked a descriptor\n", stderr);
        return 98;
    }
    int closed = !fclose(symbols);
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("native library validation leaked memory\n", stderr);
            return 98;
        }
    if (!closed)
        return 2;
    printf("%d %u %u\n", ok, attempts, os_attempts);
    return 0;
}
