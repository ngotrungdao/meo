#define main header_probe_main
#include "linux_native_header_probe.c"
#undef main
#include <fcntl.h>
#include "host/macos/native_macos_stream.h"

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#include "host/macos/native_macos_libraries.c"
#include "native/macho64/native_macho_archive.c"
#undef free
#undef realloc
#undef calloc
#undef malloc
#include "native/macho64/native_macho_dylib.c"

static void probe_random(void *data, size_t size) {
    static unsigned calls;
    unsigned char *bytes = data;
    for (size_t i = 0; i < size; ++i)
        bytes[i] = (unsigned char)(i + (getenv("VO4_TEST_REPEAT_WITNESS") ? 0 : calls * 16));
    ++calls;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define arc4random_buf probe_random
#include "host/macos/native_macos_static.c"
#undef arc4random_buf
#undef free
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc != 6 && argc != 7 && argc != 8)
        return 2;
    FILE *symbols = tmpfile(), *object = fopen(argv[2], "rb");
    long length = -1;
    unsigned char *data = NULL;
    int uncalled = getenv("VO4_TEST_STATIC_UNCALLED") != NULL;
    if (!symbols || !object || fputs(uncalled ? "add 2 0\n" : "add 2 1\n", symbols) == EOF ||
        (argc == 7 && fputs("subtract 2 1\n", symbols) == EOF) ||
        fseek(object, 0, SEEK_END) || (length = ftell(object)) <= 0 ||
        fseek(object, 0, SEEK_SET) || !(data = malloc((size_t)length)) ||
        fread(data, 1, (size_t)length, object) != (size_t)length || fclose(object))
        return 2;
    fail_at = (unsigned)strtoul(argv[5], NULL, 10);
    unsigned descriptors = 0;
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            ++descriptors;
    MacNativeSnapshots *snapshots = NULL;
    MacStaticArchives *prepared = NULL;
    unsigned char *runtime = NULL;
    size_t runtime_size = 0;
    const char *libraries[] = {argv[1], argc == 7 ? argv[6] : NULL};
    MacNativeStream streams[] = {{data, (size_t)length, 2}, {NULL, 0, 3}, {NULL, 0, 4}};
    MacNativeStream checked[] = {{data, (size_t)length, 0}, {NULL, 0, 0}};
    char linker[4096];
    int formatted = snprintf(linker, sizeof(linker), "-fuse-ld=%s", argv[4]);
    int ok = formatted > 0 && (size_t)formatted < sizeof(linker) &&
             validate_libraries(symbols, libraries, argc == 7 ? 2 : 1, &snapshots, 1) &&
             (argc != 8 || vo4_capture_macos_runtime_archive(argv[6], &runtime, &runtime_size));
    if (ok && getenv("VO4_TEST_PROVIDER_SCAN")) {
        NativeSymbol *provider = vo4_macos_snapshot_symbols(snapshots);
        unsigned flags = 0;
        ok = provider && !provider->next &&
             native_macho_collect_provider_references(vo4_macos_archive_data(snapshots, 0),
                                                       vo4_macos_archive_size(snapshots, 0),
#if defined(__aarch64__) || defined(__arm64__)
                                                       0x0100000cu,
#else
                                                       0x01000007u,
#endif
                                                       provider, provider, &flags, 1) &&
             (flags & NATIVE_MACHO_REF_DEFINITION);
    }
    if (ok && getenv("VO4_TEST_NAME_MEMBERS")) {
        unsigned char *named = NULL;
        size_t named_size = 0;
#if defined(__aarch64__) || defined(__arm64__)
        unsigned cpu = 0x0100000cu;
#else
        unsigned cpu = 0x01000007u;
#endif
        NativeSymbol *provider = vo4_macos_snapshot_symbols(snapshots);
        unsigned flags = 0;
        ok = native_macho_name_archive_members(vo4_macos_archive_data(snapshots, 0),
                                                vo4_macos_archive_size(snapshots, 0), cpu,
                                                &named, &named_size) && named && named_size &&
             provider && !provider->next &&
             native_macho_collect_member_references(named, named_size, cpu, 0, provider, &flags, 1) &&
             (flags & NATIVE_MACHO_REF_DEFINITION);
        probe_free(named);
    }
    if (ok) {
        checked[1].data = runtime;
        checked[1].size = runtime_size;
        ok = vo4_prepare_macos_static_archives(snapshots, checked, argc == 8 ? 2 : 1, &prepared);
        if (uncalled && vo4_macos_snapshot_symbols(snapshots)->called != ok) {
            fputs("static reference discovery did not update atomically\n", stderr);
            return 98;
        }
    }
    if (ok) {
        streams[1].data = vo4_macos_static_archive_data(prepared, 0);
        streams[1].size = vo4_macos_static_archive_size(prepared, 0);
        char *arguments[] = {"/usr/bin/clang", linker, "object", "archive", NULL,
                             "-Wl,-u,_add", NULL, "-o", argv[3], NULL};
        size_t count = 2;
        if (argc == 8) {
            char *runtime_arguments[] = {"/usr/bin/clang", linker, "-nostdlib", "object", "archive",
                                         "runtime", "-Wl,-u,_add", "-o", argv[3], argv[7], NULL};
            streams[0].argument = 3;
            streams[1].argument = 4;
            streams[2] = (MacNativeStream){runtime, runtime_size, 5};
            ok = vo4_macos_stream_link("/usr/bin/clang", runtime_arguments, streams, 3) &&
                 vo4_verify_macos_static_image(argv[3], prepared, 0);
        } else if (argc == 7) {
            streams[2].data = vo4_macos_static_archive_data(prepared, 1);
            streams[2].size = vo4_macos_static_archive_size(prepared, 1);
            arguments[4] = "archive";
            arguments[6] = "-Wl,-u,_subtract";
            count = 3;
        } else {
            arguments[4] = "-Wl,-u,_add";
            arguments[5] = "-o";
            arguments[6] = argv[3];
            arguments[7] = NULL;
        }
        if (argc != 8)
            ok = vo4_macos_stream_link("/usr/bin/clang", arguments, streams, count) &&
                 vo4_verify_macos_static_image(argv[3], prepared, 0);
    }
    vo4_release_macos_static_archives(prepared);
    vo4_release_macos_snapshots(snapshots);
    probe_free(runtime);
    free(data);
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            --descriptors;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("static archive preparation leaked memory\n", stderr);
            return 98;
        }
    if (descriptors) {
        fputs("static archive preparation leaked a descriptor\n", stderr);
        return 98;
    }
    if (fclose(symbols))
        return 2;
    printf("%d %u\n", ok, attempts);
    return 0;
}
