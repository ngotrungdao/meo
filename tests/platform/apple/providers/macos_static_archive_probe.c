#define main header_probe_main
#include "../../linux/providers/linux_native_header_probe.c"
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
        bytes[i] = (unsigned char)(i + (getenv("MEO_TEST_REPEAT_WITNESS") ? 0 : calls * 16));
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

static unsigned char *read_probe_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    long length = -1;
    unsigned char *data = NULL;
    if (!file || fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) || !(data = malloc(length ? (size_t)length : 1)) ||
        fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    if (file && fclose(file)) {
        free(data);
        data = NULL;
    }
    if (data)
        *size = (size_t)length;
    return data;
}

static int create_probe_output(char *path, size_t size, const char *target, const char *tag) {
    int length = snprintf(path, size, "%s.%s.XXXXXX", target, tag);
    if (length < 0 || (size_t)length >= size)
        return 0;
    int fd = mkstemp(path);
    if (fd < 0)
        return 0;
    if (close(fd)) {
        unlink(path);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    if (argc == 15 && !strcmp(argv[1], "--prepare-map")) {
        size_t map_size = 0, object_size = 0, final_map_size = 0, stub_size = 0;
        unsigned char *map = NULL;
        unsigned char *object = read_probe_file(argv[5], &object_size), *final_map = NULL;
        unsigned char *stub = read_probe_file(argv[7], &stub_size);
        FILE *symbol_file = tmpfile();
        MacNativeSnapshots *snapshots = NULL;
        MacStaticArchives *prepared = NULL;
        const char *libraries[] = {argv[3], argv[4]};
        MacNativeMapArchive records[] = {{(int)strtol(argv[8], NULL, 10), 3},
                                          {(int)strtol(argv[9], NULL, 10), 1}};
        const char *competing = getenv("MEO_TEST_COMPETING_OBJECT");
        const char *other[] = {competing};
        unsigned cpu = (unsigned)strtoul(argv[10], NULL, 0), references[3] = {0};
        int object_fd = -1, stub_fd = -1;
        MacNativeMapInputs inputs = {&object_fd, 1, records, 2, other, 0, argv[6], cpu, &stub_fd, 1};
        MacNativeStream archives[2] = {{0}}, objects[] = {{object, object_size, 0}};
        MacNativeStream streams[4];
        unsigned char selected[4], final_selected[4];
        unsigned start = 0, used = 0;
        int ok = 0, changed = 0, phase = 0, first_created = 0, final_created = 0;
        char first_output[4096], final_output[4096];
        if (!object || !stub || !symbol_file ||
            fputs("map_dep 0 0\nmap_unused 0 0\nmap_root 0 1\n", symbol_file) == EOF ||
            !validate_libraries(symbol_file, libraries, 2, &snapshots, 1))
            goto prepare_map_cleanup;
        char linker[4096];
        int length = snprintf(linker, sizeof(linker), "-fuse-ld=%s", argv[12]);
        if (length < 0 || (size_t)length >= sizeof(linker) ||
            !create_probe_output(first_output, sizeof(first_output), argv[13], "first"))
            goto prepare_map_cleanup;
        first_created = 1;
        for (size_t i = 0; i < 2; ++i) {
            archives[i].data = meo_macos_archive_data(snapshots, i);
            archives[i].size = meo_macos_archive_size(snapshots, i);
            archives[i].argument = i + 4;
        }
        /* Both links consume this object snapshot and archives derived from
           the same captured archive snapshots. */
        streams[0] = (MacNativeStream){object, object_size, 3};
        streams[1] = archives[0];
        streams[2] = archives[1];
        streams[3] = (MacNativeStream){stub, stub_size, 7};
        char *first_arguments[] = {argv[11], "-dynamiclib", linker, "object", "first", "second",
                                   "-nostdlib", "stub", "-Xlinker", "-map", "-Xlinker", "map",
                                   "-o", first_output, NULL};
        int fds[4];
        if (!meo_macos_stream_link_map(argv[11], first_arguments, streams, 4, 11, 1048576,
                                        &map, &map_size, fds))
            goto prepare_map_cleanup;
        if (getenv("MEO_TEST_REMOVE_OBJECT_AFTER_FIRST") && unlink(argv[5]))
            goto prepare_map_cleanup;
        if (getenv("MEO_TEST_REMOVE_STUB_AFTER_FIRST") && unlink(argv[7]))
            goto prepare_map_cleanup;
        if (getenv("MEO_TEST_REPLACE_STUB_AFTER_FIRST")) {
            FILE *replacement = fopen(argv[7], "wb");
            if (!replacement)
                goto prepare_map_cleanup;
            int written = fputs("replacement", replacement) != EOF;
            if (fclose(replacement))
                written = 0;
            if (!written)
                goto prepare_map_cleanup;
        }
        inputs.output_path = first_output;
        object_fd = fds[0];
        records[0].fd = fds[1];
        records[1].fd = fds[2];
        stub_fd = fds[3];
        start = attempts;
        unsigned failure = (unsigned)strtoul(argv[14], NULL, 10);
        fail_at = failure ? start + failure : 0;
        NativeSymbol *symbols = meo_macos_snapshot_symbols(snapshots);
        if (!meo_macos_parse_link_map(map, map_size, &inputs, selected, sizeof(selected)) ||
            !meo_macos_collect_extracted_references(map, map_size, &inputs, archives, 2,
                                                     symbols, references, 3))
            goto prepare_map_cleanup;
        if (getenv("MEO_TEST_EXTRA_WEAK"))
            references[0] = NATIVE_MACHO_REF_WEAK;
        if (getenv("MEO_TEST_EXTRA_INVALID"))
            references[0] |= 16;
        size_t count = getenv("MEO_TEST_EXTRA_SHORT") ? 2 : 3;
        if (!meo_prepare_macos_static_archives_with_references(snapshots, objects, 1,
                                                               references, count, &prepared))
            goto prepare_map_cleanup;
        if (prepared->witness_count != 2 || strcmp(prepared->symbols[0].name, "map_dep") ||
            strcmp(prepared->symbols[1].name, "map_root"))
            goto prepare_map_cleanup;
        phase = 1;
        for (size_t i = 0; i < 2; ++i) {
            archives[i].data = meo_macos_static_archive_data(prepared, i);
            archives[i].size = meo_macos_static_archive_size(prepared, i);
        }
        if (!create_probe_output(final_output, sizeof(final_output), argv[13], "final"))
            goto prepare_map_cleanup;
        final_created = 1;
        char *arguments[17] = {argv[11], "-dynamiclib", linker, "object"};
        size_t argument = 4;
        if (competing)
            arguments[argument++] = (char *)competing;
        archives[0].argument = argument;
        arguments[argument++] = "first";
        archives[1].argument = argument;
        arguments[argument++] = "second";
        arguments[argument++] = "-nostdlib";
        streams[3].argument = argument;
        arguments[argument++] = "stub";
        arguments[argument++] = "-Xlinker";
        arguments[argument++] = "-map";
        arguments[argument++] = "-Xlinker";
        size_t map_argument = argument;
        arguments[argument++] = "map";
        arguments[argument++] = "-o";
        arguments[argument++] = final_output;
        arguments[argument] = NULL;
        streams[1] = archives[0];
        streams[2] = archives[1];
        if (!meo_macos_stream_link_map(argv[11], arguments, streams, 4, map_argument, 1048576,
                                        &final_map, &final_map_size, fds))
            goto prepare_map_cleanup;
        object_fd = fds[0];
        records[0].fd = fds[1];
        records[1].fd = fds[2];
        stub_fd = fds[3];
        inputs.output_path = final_output;
        if (competing)
            inputs.other_count = 1;
        if (!meo_macos_parse_link_map(final_map, final_map_size, &inputs,
                                       final_selected, sizeof(final_selected)))
            goto prepare_map_cleanup;
        phase = 2;
        if (memcmp(selected, final_selected, sizeof(selected)))
            goto prepare_map_cleanup;
        phase = 3;
        if (getenv("MEO_TEST_CORRUPT_TRANSITIVE"))
            prepared->witnesses[0][12] = prepared->witnesses[0][12] == '0' ? '1' : '0';
        if (!meo_verify_macos_static_image(final_output, prepared, 1))
            goto prepare_map_cleanup;
        if (unlink(first_output))
            goto prepare_map_cleanup;
        first_created = 0;
        if (fclose(symbol_file)) {
            symbol_file = NULL;
            goto prepare_map_cleanup;
        }
        symbol_file = NULL;
        if (rename(final_output, argv[13]))
            goto prepare_map_cleanup;
        final_created = 0;
        ok = 1;
prepare_map_cleanup:
        if (first_created && unlink(first_output) && errno != ENOENT)
            ok = 0;
        if (final_created && unlink(final_output) && errno != ENOENT)
            ok = 0;
        if (snapshots) {
            NativeSymbol *symbol = meo_macos_snapshot_symbols(snapshots);
            changed = !symbol || symbol->called || !symbol->next || symbol->next->called ||
                      !symbol->next->next || !symbol->next->next->called;
        }
        used = attempts - start;
        meo_release_macos_static_archives(prepared);
        meo_release_macos_snapshots(snapshots);
        if (symbol_file && fclose(symbol_file))
            ok = 0;
        free(final_map);
        free(map);
        free(object);
        free(stub);
        for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
            if (live[i]) {
                fputs("extracted reference preparation leaked memory\n", stderr);
                return 98;
            }
        printf("%d %u %d %d\n", ok, used, changed, phase);
        return 0;
    }
    if (argc == 12 && !strcmp(argv[1], "--collect-map")) {
        size_t sizes[3] = {0, 0, 0};
        unsigned char *data[] = {read_probe_file(argv[2], &sizes[0]),
                                 read_probe_file(argv[3], &sizes[1]),
                                 read_probe_file(argv[4], &sizes[2])};
        MacNativeStream archives[] = {{data[1], sizes[1], 0}, {data[2], sizes[2], 0}};
        MacNativeMapArchive records[] = {{(int)strtol(argv[8], NULL, 10), 3},
                                          {(int)strtol(argv[9], NULL, 10), 1}};
        const char *other[] = {argv[6], argv[7]};
        MacNativeMapInputs inputs = {NULL, 0, records, 2, other, 2, argv[5],
                                     (unsigned)strtoul(argv[10], NULL, 0)};
        NativeSymbol symbols[3] = {{0}};
        symbols[0].name = "map_dep";
        symbols[1].name = "unextracted";
        symbols[2].name = "map_root";
        symbols[0].next = &symbols[1];
        symbols[1].next = &symbols[2];
        unsigned flags[] = {16, 16, 16};
        fail_at = (unsigned)strtoul(argv[11], NULL, 10);
        int ok = data[0] && data[1] && data[2] &&
                 meo_macos_collect_extracted_references(data[0], sizes[0], &inputs, archives, 2,
                                                         symbols, flags, 3);
        for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
            if (live[i]) {
                fputs("extracted reference collection leaked memory\n", stderr);
                return 98;
            }
        for (size_t i = 0; i < 3; ++i)
            free(data[i]);
        printf("%d %u %u %u %u\n", ok, attempts, flags[0], flags[1], flags[2]);
        return 0;
    }
    if (argc != 6 && argc != 7 && argc != 8)
        return 2;
    FILE *symbols = tmpfile(), *object = fopen(argv[2], "rb");
    long length = -1;
    unsigned char *data = NULL;
    int uncalled = getenv("MEO_TEST_STATIC_UNCALLED") != NULL;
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
             (argc != 8 || meo_capture_macos_runtime_archive(argv[6], &runtime, &runtime_size));
    if (ok && getenv("MEO_TEST_PROVIDER_SCAN")) {
        NativeSymbol *provider = meo_macos_snapshot_symbols(snapshots);
        unsigned flags = 0;
        ok = provider && !provider->next &&
             native_macho_collect_provider_references(meo_macos_archive_data(snapshots, 0),
                                                       meo_macos_archive_size(snapshots, 0),
#if defined(__aarch64__) || defined(__arm64__)
                                                       0x0100000cu,
#else
                                                       0x01000007u,
#endif
                                                       provider, provider, &flags, 1) &&
             (flags & NATIVE_MACHO_REF_DEFINITION);
    }
    if (ok && getenv("MEO_TEST_NAME_MEMBERS")) {
        unsigned char *named = NULL;
        size_t named_size = 0, member_count = 0;
#if defined(__aarch64__) || defined(__arm64__)
        unsigned cpu = 0x0100000cu;
#else
        unsigned cpu = 0x01000007u;
#endif
        NativeSymbol *provider = meo_macos_snapshot_symbols(snapshots);
        unsigned flags = 0;
        ok = native_macho_name_archive_members(meo_macos_archive_data(snapshots, 0),
                                                meo_macos_archive_size(snapshots, 0), cpu,
                                                &named, &named_size) && named && named_size &&
             native_macho_named_archive_count(named, named_size, cpu, &member_count) && member_count == 1 &&
             provider && !provider->next &&
             native_macho_collect_member_references(named, named_size, cpu, 0, provider, &flags, 1) &&
             (flags & NATIVE_MACHO_REF_DEFINITION);
        probe_free(named);
    }
    if (ok) {
        checked[1].data = runtime;
        checked[1].size = runtime_size;
        ok = meo_prepare_macos_static_archives(snapshots, checked, argc == 8 ? 2 : 1, &prepared);
        if (uncalled && meo_macos_snapshot_symbols(snapshots)->called != ok) {
            fputs("static reference discovery did not update atomically\n", stderr);
            return 98;
        }
    }
    if (ok) {
        streams[1].data = meo_macos_static_archive_data(prepared, 0);
        streams[1].size = meo_macos_static_archive_size(prepared, 0);
        char *arguments[] = {"/usr/bin/clang", linker, "object", "archive", NULL,
                             "-Wl,-u,_add", NULL, "-o", argv[3], NULL};
        size_t count = 2;
        if (argc == 8) {
            char *runtime_arguments[] = {"/usr/bin/clang", linker, "-nostdlib", "object", "archive",
                                         "runtime", "-Wl,-u,_add", "-o", argv[3], argv[7], NULL};
            streams[0].argument = 3;
            streams[1].argument = 4;
            streams[2] = (MacNativeStream){runtime, runtime_size, 5};
            ok = meo_macos_stream_link("/usr/bin/clang", runtime_arguments, streams, 3) &&
                 meo_verify_macos_static_image(argv[3], prepared, 0);
        } else if (argc == 7) {
            streams[2].data = meo_macos_static_archive_data(prepared, 1);
            streams[2].size = meo_macos_static_archive_size(prepared, 1);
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
            ok = meo_macos_stream_link("/usr/bin/clang", arguments, streams, count) &&
                 meo_verify_macos_static_image(argv[3], prepared, 0);
    }
    meo_release_macos_static_archives(prepared);
    meo_release_macos_snapshots(snapshots);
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
