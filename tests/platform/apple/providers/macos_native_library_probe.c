#define main header_probe_main
#include "../../linux/providers/linux_native_header_probe.c"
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

static ssize_t probe_read(int fd, void *data, size_t size) {
    static int interrupted;
    if (!interrupted && getenv("MEO_TEST_READ_EINTR")) {
        interrupted = 1;
        errno = EINTR;
        return -1;
    }
    return fail_os_call() ? -1 : read(fd, data, size);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define open probe_open
#define fstat probe_fstat
#define close probe_close
#define read probe_read
#include "host/macos/native_macos_libraries.c"
#include "native/macho64/native_macho_archive.c"
#undef read
#undef close
#undef fstat
#undef open
#include "host/macos/native_macos_system.h"
#undef free
#undef realloc
#undef calloc
#undef malloc
#include "native/macho64/native_macho_dylib.c"
#include "host/macos/native_macos_image.c"

static int matches_file(const unsigned char *data, size_t size, const char *path) {
    FILE *file = path ? fopen(path, "rb") : NULL;
    unsigned char buffer[4096];
    size_t offset = 0, count;
    int ok = file != NULL;
    if (file) {
        while ((count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
            if (count > size - offset || memcmp(buffer, data + offset, count)) {
                ok = 0;
                break;
            }
            offset += count;
        }
        if (ferror(file) || offset != size)
            ok = 0;
        if (fclose(file))
            ok = 0;
    }
    return ok;
}

int main(int argc, char **argv) {
    if (argc < 5 || argc > 8)
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols)
        return 2;
    int stage = atoi(argv[3]);
    fputs("add 2 1\n", symbols);
    if (stage == 11 || stage == 13)
        fputs("subtract 2 1\n", symbols);
    const char *libraries[] = {argv[1], argc >= 6 ? argv[5] : NULL};
    if (stage == 11 && argc != 6)
        return 2;
    if ((stage == 13) != (argc == 8))
        return 2;
    unsigned descriptors = 0;
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            ++descriptors;
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    os_fail_at = (unsigned)strtoul(argv[4], NULL, 10);
    MacNativeSnapshots *snapshots = NULL;
    int ok;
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
                                                      "meo_witness_0", &marked, &marked_size);
            else
                ok = native_mark_macho_local_witness_object(data, (size_t)length, cpu, "native_value",
                                                            "meo_witness_0", &marked, &marked_size);
        } else if (stage == 3 || stage == 6) {
            NativeSymbol native = {0}, third = {0};
            const char *names[] = {"meo_witness_0", "meo_witness_1"};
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
            const char *names[] = {"meo_available_0", "meo_available_1"};
            ok = native_macho_witness_names_available(data, (size_t)length, cpu, names, 2);
        } else {
            NativeSymbol native = {0}, third = {0};
            const char *names[] = {stage == 4 ? "meo_archive_0" : "meo_local_0",
                                   stage == 4 ? "meo_archive_2" : "meo_local_2"};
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
    } else if (stage == 17) {
        FILE *file = fopen(argv[1], "rb");
        long length = -1;
        unsigned char *data = NULL;
        ok = argc == 7 && file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length;
        if (file && fclose(file))
            ok = 0;
        const unsigned char *slice = data;
        size_t size = length < 0 ? 0 : (size_t)length;
        if (ok)
            ok = native_select_macho_exact_slice(&slice, &size, (unsigned)strtoul(argv[5], NULL, 0)) &&
                 matches_file(slice, size, argv[6]);
        free(data);
    } else if (stage == 15 || stage == 16) {
        unsigned char *runtime = NULL;
        size_t size = 0;
        ok = meo_capture_macos_runtime_archive(argv[1], &runtime, &size);
        if (ok && stage == 15) {
            ok = matches_file(runtime, size, argc == 6 ? argv[5] : NULL);
        } else if (ok && stage == 16) {
            unsigned char *original = malloc(size);
            if (!original) {
                ok = 0;
            } else {
                memcpy(original, runtime, size);
                FILE *file = fopen(argv[1], "wb");
                int written = file && fwrite("replaced", 1, 8, file) == 8;
                if (file && fclose(file))
                    written = 0;
                ok = written && !memcmp(original, runtime, size);
                free(original);
            }
        }
        if (!ok && (runtime || size) && (fail_at || os_fail_at)) {
            fputs("failed runtime snapshot returned partial output\n", stderr);
            return 98;
        }
        probe_free(runtime);
    } else {
        ok = validate_libraries(symbols, libraries, (stage == 11 || stage == 13) ? 2 : 1,
                                stage ? &snapshots : NULL, stage >= 9);
    }
    if (ok && stage >= 9 && stage <= 13) {
        NativeSymbol *add = snapshots->symbols, *subtract = add ? add->next : NULL;
        ok = snapshots->archive_count == 1 && snapshots->count == (stage == 11 || stage == 13 ? 1u : 0u) &&
             snapshots->archives[0].size >= 8 &&
             !memcmp(snapshots->archives[0].data, "!<arch>\n", 8) &&
             add && !strcmp(add->name, "add") && add->mac_static && add->mac_provider == 0 &&
             ((stage != 11 && stage != 13) || (subtract && !strcmp(subtract->name, "subtract") &&
                                               !subtract->mac_static && subtract->mac_provider == 0));
        if (ok && stage == 10) {
            size_t size = snapshots->archives[0].size;
            unsigned char *original = malloc(size);
            if (!original) {
                ok = 0;
            } else {
                memcpy(original, snapshots->archives[0].data, size);
                FILE *file = fopen(argv[1], "wb");
                int written = file && fwrite("replaced", 1, 8, file) == 8;
                if (file && fclose(file))
                    written = 0;
                ok = written && !memcmp(original, snapshots->archives[0].data, size);
                free(original);
            }
        }
        if (ok && stage == 12) {
            ok = matches_file(snapshots->archives[0].data, snapshots->archives[0].size,
                              argc == 6 ? argv[5] : NULL);
        }
    }
    if (argc == 6 && stage != 11 && stage != 12 && stage != 15 && stage != 16)
        ok = ok && snapshots && meo_verify_macos_native_image(argv[5], snapshots, 0);
    if (ok && stage == 13) {
        /* Checked archives require the same SDK import table as a driver link. */
        MacSdkStub *sdk = meo_macos_allocate_sdk(snapshots, 1);
        ok = sdk && meo_macos_system_stub(argv[7], argv[6], sdk) &&
             meo_bind_macos_native_image(argv[6], snapshots, 0) &&
             meo_verify_macos_native_image(argv[6], snapshots, 0);
    }
    if (!meo_release_macos_snapshots(snapshots)) {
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
