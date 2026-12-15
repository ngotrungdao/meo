#define main header_probe_main
#include "linux_native_header_probe.c"
#undef main
#include <sys/mman.h>

static unsigned os_attempts, os_fail_at;

static int fail_os_call(void) {
    if (++os_attempts != os_fail_at)
        return 0;
    errno = EIO;
    return 1;
}

static int probe_shm_open(const char *name, int flags, mode_t mode) {
    return fail_os_call() ? -1 : shm_open(name, flags, mode);
}

static int probe_shm_unlink(const char *name) {
    int result = shm_unlink(name);
    return fail_os_call() ? -1 : result;
}

static int probe_ftruncate(int fd, off_t size) {
    return fail_os_call() ? -1 : ftruncate(fd, size);
}

static void *probe_mmap(void *address, size_t size, int protection, int flags, int fd, off_t offset) {
    return fail_os_call() ? MAP_FAILED : mmap(address, size, protection, flags, fd, offset);
}

static int probe_munmap(void *address, size_t size) {
    int result = munmap(address, size);
    return fail_os_call() ? -1 : result;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define shm_open probe_shm_open
#define shm_unlink probe_shm_unlink
#define ftruncate probe_ftruncate
#define mmap probe_mmap
#define munmap probe_munmap
#include "host/macos/native_macos_libraries.c"
#undef munmap
#undef mmap
#undef ftruncate
#undef shm_unlink
#undef shm_open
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
    int ok = validate_libraries(symbols, libraries, 1, atoi(argv[3]) ? &snapshots : NULL);
    if (!vo4_release_macos_snapshots(snapshots))
        return 2;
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
