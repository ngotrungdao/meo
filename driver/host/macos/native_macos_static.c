#define _DARWIN_C_SOURCE 1
#include "native_macos_static.h"
#include "../../native/macho64/native_macho_archive.h"
#include <stdlib.h>
#include <string.h>

struct MacStaticArchives {
    MacNativeSnapshots *snapshots;
    unsigned char **marked;
    size_t *sizes;
    NativeSymbol *symbols;
    char **witnesses;
    size_t archive_count, witness_count;
};

int meo_macos_collect_extracted_references(const unsigned char *map, size_t map_size,
                                            const MacNativeMapInputs *inputs,
                                            const MacNativeStream *archives, size_t archive_count,
                                            NativeSymbol *symbols, unsigned *references,
                                            size_t symbol_count) {
    unsigned char *selected = NULL;
    unsigned *found = NULL;
    size_t total = 0, count = 0;
    int ok = 0;
    if (!map || !inputs || archive_count != inputs->archive_count ||
        (archive_count && (!archives || !inputs->archives)) ||
        (symbol_count && !references) || symbol_count > SIZE_MAX / sizeof(*found))
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->name || count == symbol_count)
            goto cleanup;
        ++count;
    }
    if (count != symbol_count)
        goto cleanup;
    for (size_t i = 0; i < archive_count; ++i) {
        size_t members = 0;
        if (!native_macho_named_archive_count(archives[i].data, archives[i].size, inputs->cpu, &members) ||
            members != inputs->archives[i].member_count || members > SIZE_MAX - total)
            goto cleanup;
        total += members;
    }
    if (!(selected = calloc(total ? total : 1, 1)) ||
        (symbol_count && !(found = calloc(symbol_count, sizeof(*found)))) ||
        !meo_macos_parse_link_map(map, map_size, inputs, selected, total))
        goto cleanup;
    size_t offset = 0;
    for (size_t i = 0; i < archive_count; ++i) {
        size_t members = inputs->archives[i].member_count;
        if (!native_macho_collect_selected_member_references(archives[i].data, archives[i].size,
                                                               inputs->cpu, selected + offset, members,
                                                               symbols, found, symbol_count))
            goto cleanup;
        offset += members;
    }
    for (size_t i = 0; i < symbol_count; ++i)
        references[i] |= found[i];
    ok = 1;
cleanup:
    free(found);
    free(selected);
    if (!ok)
        fputs("could not collect macOS extracted archive references\n", stderr);
    return ok;
}

void meo_release_macos_static_archives(MacStaticArchives *archives) {
    if (!archives)
        return;
    for (size_t i = 0; i < archives->archive_count; ++i)
        free(archives->marked ? archives->marked[i] : NULL);
    for (size_t i = 0; i < archives->witness_count; ++i)
        free(archives->witnesses ? archives->witnesses[i] : NULL);
    free(archives->marked);
    free(archives->sizes);
    free(archives->symbols);
    free(archives->witnesses);
    free(archives);
}

const unsigned char *meo_macos_static_archive_data(const MacStaticArchives *archives, size_t index) {
    return archives->marked[index] ? archives->marked[index] :
           meo_macos_archive_data(archives->snapshots, index);
}

size_t meo_macos_static_archive_size(const MacStaticArchives *archives, size_t index) {
    return archives->marked[index] ? archives->sizes[index] :
           meo_macos_archive_size(archives->snapshots, index);
}

static int prepare_static_archives(MacNativeSnapshots *snapshots,
                                   const MacNativeStream *objects, size_t object_count,
                                   const unsigned *extracted, size_t extracted_count,
                                   int mark_all, MacStaticArchives **result) {
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned cpu = 0x0100000cu;
#elif defined(__x86_64__)
    const unsigned cpu = 0x01000007u;
#else
    const unsigned cpu = 0;
#endif
    MacStaticArchives *prepared = NULL;
    NativeSymbol *group = NULL;
    const char **names = NULL;
    unsigned *references = NULL;
    size_t symbol_index = 0;
    int ok = 0;
    if (!result) {
        fputs("invalid macOS static archive output\n", stderr);
        return 0;
    }
    *result = NULL;
    size_t archive_count = meo_macos_archive_count(snapshots), count = 0, symbol_count = 0;
    if (!cpu || !archive_count || (object_count && !objects))
        goto cleanup;
    for (NativeSymbol *symbol = meo_macos_snapshot_symbols(snapshots); symbol; symbol = symbol->next) {
        if (symbol_count == SIZE_MAX)
            goto cleanup;
        ++symbol_count;
    }
    if ((extracted && extracted_count != symbol_count) || (!extracted && extracted_count))
        goto cleanup;
    for (size_t i = 0; extracted && i < symbol_count; ++i)
        if (extracted[i] & ~(NATIVE_MACHO_REF_STRONG | NATIVE_MACHO_REF_WEAK |
                             NATIVE_MACHO_REF_INDIRECT | NATIVE_MACHO_REF_DEFINITION))
            goto cleanup;
    if (symbol_count > SIZE_MAX / sizeof(*references) ||
        (symbol_count && !(references = calloc(symbol_count, sizeof(*references)))))
        goto cleanup;
    for (size_t i = 0; i < object_count; ++i) {
        if (objects[i].data && objects[i].size >= 8 && !memcmp(objects[i].data, "!<arch>\n", 8))
            continue;
        if (!native_macho_collect_references(objects[i].data, objects[i].size, cpu,
                                              meo_macos_snapshot_symbols(snapshots), references, symbol_count))
            goto cleanup;
    }
    for (NativeSymbol *symbol = meo_macos_snapshot_symbols(snapshots);
         symbol; symbol = symbol->next, ++symbol_index) {
        unsigned flags = references[symbol_index] | (extracted ? extracted[symbol_index] : 0);
        if (symbol->mac_static && !symbol->called &&
            !(flags & NATIVE_MACHO_REF_STRONG) &&
            (flags & (NATIVE_MACHO_REF_WEAK | NATIVE_MACHO_REF_INDIRECT))) {
            fputs("weak or indirect macOS static references require additional verification\n", stderr);
            goto cleanup;
        }
        if (symbol->mac_static && (mark_all || symbol->called || (flags & NATIVE_MACHO_REF_STRONG))) {
            if (symbol->mac_provider >= archive_count || count == SIZE_MAX)
                goto cleanup;
            ++count;
        }
    }
    if (archive_count > SIZE_MAX / sizeof(*prepared->marked) ||
        archive_count > SIZE_MAX / sizeof(*prepared->sizes) ||
        count > SIZE_MAX / sizeof(*prepared->symbols) ||
        count > SIZE_MAX / sizeof(*prepared->witnesses) ||
        !(prepared = calloc(1, sizeof(*prepared))))
        goto cleanup;
    prepared->snapshots = snapshots;
    prepared->archive_count = archive_count;
    prepared->witness_count = count;
    if (!(prepared->marked = calloc(archive_count, sizeof(*prepared->marked))) ||
        !(prepared->sizes = calloc(archive_count, sizeof(*prepared->sizes))))
        goto cleanup;
    if (count) {
        if (!(prepared->symbols = calloc(count, sizeof(*prepared->symbols))) ||
            !(prepared->witnesses = calloc(count, sizeof(*prepared->witnesses))) ||
            !(group = calloc(count, sizeof(*group))) ||
            !(names = calloc(count, sizeof(*names))))
            goto cleanup;
        size_t n = 0;
        symbol_index = 0;
        for (NativeSymbol *symbol = meo_macos_snapshot_symbols(snapshots);
             symbol; symbol = symbol->next, ++symbol_index) {
            unsigned flags = references[symbol_index] | (extracted ? extracted[symbol_index] : 0);
            if (!symbol->mac_static ||
                (!mark_all && !symbol->called && !(flags & NATIVE_MACHO_REF_STRONG)))
                continue;
            unsigned char random[16];
            static const char hex[] = "0123456789abcdef";
            arc4random_buf(random, sizeof(random));
            prepared->witnesses[n] = malloc(sizeof("meo_witness_") + sizeof(random) * 2);
            if (!prepared->witnesses[n])
                goto cleanup;
            memcpy(prepared->witnesses[n], "meo_witness_", sizeof("meo_witness_") - 1);
            for (size_t i = 0; i < sizeof(random); ++i) {
                prepared->witnesses[n][sizeof("meo_witness_") - 1 + i * 2] = hex[random[i] >> 4];
                prepared->witnesses[n][sizeof("meo_witness_") + i * 2] = hex[random[i] & 15];
            }
            prepared->witnesses[n][sizeof("meo_witness_") - 1 + sizeof(random) * 2] = 0;
            prepared->symbols[n] = *symbol;
            prepared->symbols[n].called = !mark_all || symbol->called || (flags & NATIVE_MACHO_REF_STRONG);
            prepared->symbols[n].next = n + 1 < count ? &prepared->symbols[n + 1] : NULL;
            ++n;
        }
        for (size_t i = 0; i < object_count; ++i)
            if (!native_macho_witness_names_available(objects[i].data, objects[i].size, cpu,
                                                       (const char *const *)prepared->witnesses, count))
                goto cleanup;
        for (size_t i = 0; i < archive_count; ++i)
            if (!native_macho_witness_names_available(meo_macos_archive_data(snapshots, i),
                                                       meo_macos_archive_size(snapshots, i), cpu,
                                                       (const char *const *)prepared->witnesses, count))
                goto cleanup;
        for (size_t i = 0; i < archive_count; ++i) {
            size_t n = 0;
            for (size_t j = 0; j < count; ++j) {
                if (prepared->symbols[j].mac_provider != i)
                    continue;
                group[n] = prepared->symbols[j];
                group[n].next = NULL;
                if (n)
                    group[n - 1].next = &group[n];
                names[n++] = prepared->witnesses[j];
            }
            if (n && !native_mark_macho_local_witness_archive(meo_macos_archive_data(snapshots, i),
                                                               meo_macos_archive_size(snapshots, i), cpu,
                                                               group, names, n, &prepared->marked[i],
                                                               &prepared->sizes[i]))
                goto cleanup;
        }
    }
    ok = 1;
cleanup:
    free(group);
    free(names);
    if (ok) {
        symbol_index = 0;
        for (NativeSymbol *symbol = meo_macos_snapshot_symbols(snapshots);
             symbol; symbol = symbol->next, ++symbol_index)
            if (symbol->mac_static && (references[symbol_index] & NATIVE_MACHO_REF_STRONG))
                symbol->called = 1;
        *result = prepared;
    } else {
        fputs("could not prepare verified macOS static archives\n", stderr);
        meo_release_macos_static_archives(prepared);
    }
    free(references);
    return ok;
}

int meo_prepare_macos_static_archives(MacNativeSnapshots *snapshots,
                                      const MacNativeStream *objects, size_t object_count,
                                      MacStaticArchives **result) {
    return prepare_static_archives(snapshots, objects, object_count, NULL, 0, 0, result);
}

/* Mark even declarations that have no direct caller. If another archive
   extracts their member, the final definition must carry its own marker.
   A marker is local and never creates an undefined reference. */
int meo_prepare_macos_link_inputs(MacNativeSnapshots *snapshots,
                                   const MacNativeStream *objects, size_t object_count,
                                   MacStaticArchives **result) {
    return prepare_static_archives(snapshots, objects, object_count, NULL, 0, 1, result);
}

int meo_prepare_macos_static_archives_with_references(MacNativeSnapshots *snapshots,
                                                      const MacNativeStream *objects, size_t object_count,
                                                      const unsigned *extracted, size_t symbol_count,
                                                      MacStaticArchives **result) {
    if (!extracted) {
        if (result)
            *result = NULL;
        fputs("invalid macOS extracted references\n", stderr);
        return 0;
    }
    return prepare_static_archives(snapshots, objects, object_count, extracted, symbol_count, 0, result);
}

int meo_verify_macos_static_image(const char *path, const MacStaticArchives *archives, int library) {
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned cpu = 0x0100000cu;
#elif defined(__x86_64__)
    const unsigned cpu = 0x01000007u;
#else
    const unsigned cpu = 0;
#endif
    if (!path || !archives || !cpu) {
        fputs("invalid macOS static image verification arguments\n", stderr);
        return 0;
    }
    if (!archives->witness_count)
        return 1;
    FILE *file = fopen(path, "rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length &&
             native_verify_macho_selected_witnesses(data, (size_t)length, cpu, library,
                                                      archives->symbols,
                                                      (const char *const *)archives->witnesses,
                                                      archives->witness_count);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify static providers in macOS image\n", stderr);
    return ok;
}
