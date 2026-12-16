#define main header_probe_main
#include "linux_native_header_probe.c"
#undef main
#include <stdarg.h>

static unsigned os_attempts, os_fail_at;

static int fail_os_call(void) {
    if (++os_attempts != os_fail_at)
        return 0;
    errno = EIO;
    return 1;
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

static int probe_fstat(int fd, struct stat *info) {
    return fail_os_call() ? -1 : fstat(fd, info);
}

static int probe_close(int fd) {
    int result = close(fd);
    return fail_os_call() ? -1 : result;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define open probe_open
#define fstat probe_fstat
#define close probe_close
#include "host/macos/native_macos_libraries.c"
#include "native/macho64/native_macho_archive.c"
#undef close
#undef fstat
#undef open
#undef free
#undef realloc
#undef calloc
#undef malloc
#include "native/macho64/native_macho_dylib.c"
#include "host/macos/native_macos_image.c"

int main(int argc, char **argv) {
    if (argc != 5 && argc != 6)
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
    int stage = atoi(argv[3]), ok;
    if (stage >= 2 && stage <= 8) {
        FILE *input = fopen(argv[1], "rb");
        long length;
        unsigned char *data = NULL, *marked = NULL;
        size_t marked_size = 0;
        int read = input && !fseek(input, 0, SEEK_END) && (length = ftell(input)) >= 0 &&
                   !fseek(input, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
                   fread(data, 1, (size_t)length, input) == (size_t)length;
        if (input && fclose(input))
            read = 0;
        if (!read) {
            free(data);
            fclose(symbols);
            return 2;
        }
#if defined(__aarch64__) || defined(__arm64__)
        unsigned cpu = 0x0100000cu;
#else
        unsigned cpu = 0x01000007u;
#endif
        if (stage == 2 || stage == 5) {
            if (stage == 2)
                ok = native_mark_macho_witness_object(data, (size_t)length, cpu, "native_value",
                                                      "vo4_witness_0", &marked, &marked_size);
            else
                ok = native_mark_macho_local_witness_object(data, (size_t)length, cpu, "native_value",
                                                            "vo4_witness_0", &marked, &marked_size);
        } else if (stage == 3 || stage == 6) {
            NativeSymbol native = {0}, third = {0};
            const char *names[] = {"vo4_witness_0", "vo4_witness_1"};
            native.name = "native_value";
            native.next = &third;
            third.name = "third_value";
            if (stage == 3)
                ok = native_mark_macho_witness_archive(data, (size_t)length, cpu, &native, names, 2,
                                                       &marked, &marked_size);
            else
                ok = native_mark_macho_local_witness_archive(data, (size_t)length, cpu, &native, names, 2,
                                                             &marked, &marked_size);
        } else if (stage == 8) {
            const char *names[] = {"vo4_available_0", "vo4_available_1"};
            ok = native_macho_witness_names_available(data, (size_t)length, cpu, names, 2);
        } else {
            NativeSymbol native = {0}, third = {0};
            const char *names[] = {stage == 4 ? "vo4_archive_0" : "vo4_local_0",
                                   stage == 4 ? "vo4_archive_2" : "vo4_local_2"};
            native.name = "native_value";
            native.next = &third;
            third.name = "third_value";
            if (stage == 4)
                ok = native_verify_macho_witness_image(data, (size_t)length, cpu, 1, &native, names, 2);
            else
                ok = native_verify_macho_local_witness_image(data, (size_t)length, cpu, 1, &native, names, 2);
        }
        probe_free(marked);
        free(data);
    } else {
        ok = validate_libraries(symbols, libraries, 1, stage ? &snapshots : NULL);
    }
    if (argc == 6)
        ok = ok && snapshots && vo4_verify_macos_native_image(argv[5], snapshots, 0);
    if (!vo4_release_macos_snapshots(snapshots)) {
        if (!os_fail_at)
            return 2;
        ok = 0;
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
