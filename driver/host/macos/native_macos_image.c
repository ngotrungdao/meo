#include "native_macos_image.h"
#include "../../native/macho64/native_macho_dylib.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint64_t offset, size, address;
    unsigned protection;
} ImageSegment;

static int matches(const char *name, const char *symbol) {
    return name[0] == '_' && !strcmp(name + 1, symbol);
}

static void put_u32(unsigned char *data, uint32_t value) {
    data[0] = (unsigned char)value;
    data[1] = (unsigned char)(value >> 8);
    data[2] = (unsigned char)(value >> 16);
    data[3] = (unsigned char)(value >> 24);
}

static int bind_image(unsigned char *data, size_t size, MacNativeSnapshots *snapshots, int library) {
    size_t library_count = meo_macos_snapshot_count(snapshots);
    NativeSymbol *symbols = meo_macos_snapshot_symbols(snapshots);
    size_t position = 32, first_section = size;
    unsigned ordinal = 0;
    unsigned char *fixups = NULL;
    size_t fixups_size = 0;
    if (size < 32 || native_u32(data) != 0xfeedfacf || native_u32(data + 12) != (library ? 6u : 2u) ||
        !(native_u32(data + 24) & 0x80) || (native_u32(data + 24) & 0x100))
        return 0;
    uint32_t count = native_u32(data + 16), commands = native_u32(data + 20);
    if (count > commands / 8 || !native_in_range(size, 32, commands))
        return 0;
    size_t end = 32 + (size_t)commands;
    for (uint32_t i = 0; i < count; ++i) {
        if (end - position < 8)
            return 0;
        unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            return 0;
        if (kind == 0x19) {
            if (length < 72 || native_u32(command + 64) > (length - 72) / 80)
                return 0;
            for (uint32_t j = 0; j < native_u32(command + 64); ++j) {
                unsigned char *section = command + 72 + (size_t)j * 80;
                uint32_t offset = native_u32(section + 48);
                if (offset && offset < first_section)
                    first_section = offset;
            }
        } else if (kind == 0x80000034u) {
            if (fixups || length != 16)
                return 0;
            uint32_t offset = native_u32(command + 8), bytes = native_u32(command + 12);
            if (!native_in_range(size, offset, bytes) || offset < end)
                return 0;
            fixups = data + offset;
            fixups_size = bytes;
            if (offset < first_section)
                first_section = offset;
        } else if (kind == 0xc || kind == 0x80000018u || kind == 0x8000001fu ||
                   kind == 0x80000023u || kind == 0x20) {
            if (length < 24)
                return 0;
            uint32_t name_offset = native_u32(command + 8);
            if (name_offset < 24 || name_offset >= length ||
                !memchr(command + name_offset, 0, length - name_offset))
                return 0;
            const char *name = (const char *)command + name_offset;
            for (size_t j = 0; j < library_count; ++j)
                if (!strcmp(name, meo_macos_snapshot_name(snapshots, j)))
                    return 0;
            ++ordinal;
        }
        position += length;
    }
    if (position != end || !fixups || fixups_size < 28 || ordinal > 0xf0 ||
        library_count > 0xf0 - ordinal || library_count > UINT32_MAX - count)
        return 0;
    size_t needed = 0;
    for (size_t i = 0; i < library_count; ++i) {
        size_t length = strlen(meo_macos_snapshot_name(snapshots, i));
        if (length > UINT32_MAX - 32 || needed > SIZE_MAX - length - 32)
            return 0;
        needed += (24 + length + 1 + 7) & ~(size_t)7;
    }
    if (needed > UINT32_MAX - commands || end > first_section || needed > first_section - end)
        return 0;
    for (size_t i = 0; i < needed; ++i)
        if (data[end + i])
            return 0;
    if (native_u32(fixups) || native_u32(fixups + 20) != 1 || native_u32(fixups + 24))
        return 0;
    uint32_t starts = native_u32(fixups + 4), imports = native_u32(fixups + 8);
    uint32_t strings = native_u32(fixups + 12);
    uint32_t entries = native_u32(fixups + 16);
    if (starts < 28 || starts >= imports || imports > strings || strings > fixups_size ||
        !native_in_range(strings, imports, (uint64_t)entries * 4))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        symbol->linked_import = 0;
    for (uint32_t i = 0; i < entries; ++i) {
        unsigned char *entry = fixups + imports + (size_t)i * 4;
        uint32_t value = native_u32(entry), offset = value >> 9;
        if (offset >= fixups_size - strings ||
            !memchr(fixups + strings + offset, 0, fixups_size - strings - offset))
            return 0;
        const char *name = (const char *)fixups + strings + offset;
        NativeSymbol *found = NULL;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->called && matches(name, symbol->name)) {
                if (found || symbol->mac_static)
                    return 0;
                found = symbol;
            }
        if (found) {
            if ((value & 0x1ffu) != 0xfe || found->linked_import ||
                found->mac_provider >= library_count)
                return 0;
            put_u32(entry, (value & ~0x1ffu) | (ordinal + 1 + (unsigned)found->mac_provider));
            found->linked_import = 1;
        } else if ((value & 0xffu) == 0xfe) {
            return 0;
        }
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (symbol->called && !symbol->mac_static && !symbol->linked_import)
            return 0;
    position = end;
    for (size_t i = 0; i < library_count; ++i) {
        const char *name = meo_macos_snapshot_name(snapshots, i);
        size_t bytes = strlen(name) + 1, length = (24 + bytes + 7) & ~(size_t)7;
        put_u32(data + position, 0xc);
        put_u32(data + position + 4, (uint32_t)length);
        put_u32(data + position + 8, 24);
        put_u32(data + position + 16, meo_macos_snapshot_current_version(snapshots, i));
        put_u32(data + position + 20, meo_macos_snapshot_compatibility_version(snapshots, i));
        memcpy(data + position + 24, name, bytes);
        position += length;
    }
    put_u32(data + 16, count + (uint32_t)library_count);
    put_u32(data + 20, commands + (uint32_t)needed);
    return 1;
}

int meo_bind_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library) {
    FILE *file = fopen(path, "r+b");
    unsigned char *data = NULL;
    long length = -1;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length &&
             bind_image(data, (size_t)length, snapshots, library) &&
             !fseek(file, 0, SEEK_SET) &&
             fwrite(data, 1, (size_t)length, file) == (size_t)length && !fflush(file);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not bind validated macOS native imports\n", stderr);
    return ok;
}

static int mac_sdk_compare_import(const void *key, const void *element) {
    return strcmp((const char *)key, *(char *const *)element);
}

static int verify_image(const unsigned char *data, size_t size, MacNativeSnapshots *snapshots, int library) {
    size_t library_count = meo_macos_snapshot_count(snapshots);
    unsigned *dependencies = calloc(library_count ? library_count : 1, sizeof(*dependencies));
    unsigned char *bound = NULL;
    size_t sdk_count = 0;
    const MacSdkStub *sdk = meo_macos_sdk_inputs(snapshots, &sdk_count);
    const MacSdkStub *by_ordinal[0xf1] = {0};
    NativeSymbol *symbols = meo_macos_snapshot_symbols(snapshots);
    ImageSegment segments[256];
    unsigned segment_count = 0, platform = 0, dylib_ordinal = 0;
    int checked_archives = meo_macos_archive_count(snapshots) != 0, system_seen = 0;
    uint64_t image_base = 0;
    int have_base = 0;
    const unsigned char *fixups = NULL, *symtab = NULL;
    size_t fixups_size = 0, position = 32;
    int ok = 0;
    if (!dependencies || size < 32 || native_u32(data) != 0xfeedfacf ||
        native_u32(data + 12) != (library ? 6u : 2u) || !(native_u32(data + 24) & 0x80) ||
        (native_u32(data + 24) & 0x100))
        goto cleanup;
#if defined(__aarch64__) || defined(__arm64__)
    if (native_u32(data + 4) != 0x0100000cu || (native_u32(data + 8) & 0x00ffffffu) != 0)
        goto cleanup;
#elif defined(__x86_64__)
    if (native_u32(data + 4) != 0x01000007u || (native_u32(data + 8) & 0x00ffffffu) != 3)
        goto cleanup;
#else
    goto cleanup;
#endif
    uint32_t count = native_u32(data + 16), commands = native_u32(data + 20);
    if (count > commands / 8 || !native_in_range(size, 32, commands))
        goto cleanup;
    size_t end = 32 + (size_t)commands;
    for (uint32_t i = 0; i < count; ++i) {
        if (end - position < 8)
            goto cleanup;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            goto cleanup;
        if (kind == 0x19) {
            if (length < 72 || segment_count == 256)
                goto cleanup;
            uint64_t offset = native_u64(command + 40), bytes = native_u64(command + 48);
            uint64_t address = native_u64(command + 24), extent = native_u64(command + 32);
            unsigned protection = native_u32(command + 60);
            if (!native_in_range(size, offset, bytes) || bytes > extent || extent > UINT64_MAX - address)
                goto cleanup;
            if (!memcmp(command + 8, "__TEXT\0", 7) && !offset && (protection & 4)) {
                if (have_base)
                    goto cleanup;
                image_base = address;
                have_base = 1;
            }
            segments[segment_count++] = (ImageSegment){offset, bytes, address, protection};
        } else if (kind == 0x80000034u) {
            if (fixups || length != 16)
                goto cleanup;
            uint32_t offset = native_u32(command + 8), bytes = native_u32(command + 12);
            if (!native_in_range(size, offset, bytes))
                goto cleanup;
            fixups = data + offset;
            fixups_size = bytes;
        } else if (kind == 2) {
            if (symtab || length != 24)
                goto cleanup;
            symtab = command;
        } else if (kind == 0x32) {
            if (length < 24 || native_u32(command + 8) != 1 || platform ||
                native_u32(command + 20) != (length - 24) / 8)
                goto cleanup;
            platform = 1;
        } else if (kind == 0x24) {
            if (length != 16 || platform)
                goto cleanup;
            platform = 1;
        } else if (kind == 0x25 || kind == 0x2f || kind == 0x30) {
            goto cleanup;
        } else if (kind == 0xc || kind == 0x80000018u || kind == 0x8000001fu ||
                   kind == 0x80000023u || kind == 0x20) {
            if (length < 24)
                goto cleanup;
            ++dylib_ordinal;
            uint32_t offset = native_u32(command + 8);
            if (offset < 24 || offset >= length || !memchr(command + offset, 0, length - offset))
                goto cleanup;
            const char *name = (const char *)command + offset;
            int known = 0;
            if (checked_archives) {
                if (kind != 0xc || dylib_ordinal > 0xf0) goto cleanup;
                for (size_t j = 0; j < sdk_count; ++j) {
                    if (strcmp(name, sdk[j].name)) continue;
                    if (known || native_u32(command + 16) != sdk[j].current ||
                        native_u32(command + 20) != sdk[j].compatibility) goto cleanup;
                    for (unsigned k = 1; k < dylib_ordinal; ++k)
                        if (by_ordinal[k] == sdk + j) goto cleanup;
                    by_ordinal[dylib_ordinal] = sdk + j;
                    known = 1;
                }
                if (!strcmp(name, "/usr/lib/libSystem.B.dylib")) {
                    if (system_seen || !known) goto cleanup;
                    system_seen = 1;
                }
            }
            for (size_t j = 0; j < library_count; ++j)
                if (!strcmp(name, meo_macos_snapshot_name(snapshots, j))) {
                    if (known || kind != 0xc || dependencies[j] || dylib_ordinal > 0xf0)
                        goto cleanup;
                    dependencies[j] = dylib_ordinal;
                    known = 1;
                }
            if (checked_archives && !known) goto cleanup;
        }
        position += length;
    }
    if (checked_archives && !system_seen) goto cleanup;
    if (position != end || !symtab || !fixups || fixups_size < 28 || !platform || !have_base)
        goto cleanup;
    for (size_t i = 0; i < library_count; ++i)
        if (!dependencies[i])
            goto cleanup;
    uint32_t symoff = native_u32(symtab + 8), nsyms = native_u32(symtab + 12);
    uint32_t stroff = native_u32(symtab + 16), strsize = native_u32(symtab + 20);
    if (!native_in_range(size, symoff, (uint64_t)nsyms * 16) ||
        !native_in_range(size, stroff, strsize))
        goto cleanup;
    for (uint32_t i = 0; i < nsyms; ++i) {
        const unsigned char *entry = data + symoff + (size_t)i * 16;
        uint32_t offset = native_u32(entry);
        if (offset >= strsize || !memchr(data + stroff + offset, 0, strsize - offset))
            goto cleanup;
        const char *name = (const char *)data + stroff + offset;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->called && !symbol->mac_static && matches(name, symbol->name) &&
                ((entry[4] & 0x0e) != 0 || !(entry[4] & 1)))
                goto cleanup;
    }
    uint32_t starts = native_u32(fixups + 4), imports = native_u32(fixups + 8);
    uint32_t strings = native_u32(fixups + 12), nimports = native_u32(fixups + 16);
    if (native_u32(fixups) || native_u32(fixups + 20) != 1 || native_u32(fixups + 24) ||
        starts < 28 || starts >= imports || imports > strings || strings > fixups_size ||
        !native_in_range(strings, imports, (uint64_t)nimports * 4) ||
        !native_in_range(imports, starts, 4))
        goto cleanup;
    bound = calloc(nimports ? nimports : 1, 1);
    if (!bound)
        goto cleanup;
    uint32_t nsegments = native_u32(fixups + starts);
    if (nsegments != segment_count ||
        !native_in_range(imports, (uint64_t)starts + 4, (uint64_t)nsegments * 4))
        goto cleanup;
    for (uint32_t i = 0; i < nsegments; ++i) {
        uint32_t offset = native_u32(fixups + starts + 4 + (size_t)i * 4);
        if (!offset)
            continue;
        uint64_t location = (uint64_t)starts + offset;
        if (!native_in_range(imports, location, 22))
            goto cleanup;
        const unsigned char *segment = fixups + (size_t)location;
        uint32_t length = native_u32(segment);
        uint16_t page_size = native_u16(segment + 4), format = native_u16(segment + 6);
        uint16_t pages = native_u16(segment + 20);
        if (length < 22 || !native_in_range(imports, location, length) ||
            (uint64_t)22 + (uint64_t)pages * 2 > length ||
            page_size < 8 || (page_size & (page_size - 1)) || (format != 2 && format != 6) ||
            !(segments[i].protection & 1) || segments[i].address < image_base ||
            segments[i].address - image_base != segments[i].offset ||
            native_u64(segment + 8) != segments[i].offset)
            goto cleanup;
        for (uint16_t page = 0; page < pages; ++page) {
            uint16_t start = native_u16(segment + 22 + (size_t)page * 2);
            if (start == 0xffff)
                continue;
            if (start >= page_size || (start & 3))
                goto cleanup;
            uint64_t page_offset = (uint64_t)page * page_size, cursor = start;
            for (;;) {
                if (cursor > (uint64_t)page_size - 8 ||
                    !native_in_range((size_t)segments[i].size, page_offset + cursor, 8))
                    goto cleanup;
                uint64_t value = native_u64(data + (size_t)(segments[i].offset + page_offset + cursor));
                if (value >> 63) {
                    uint32_t ordinal = (uint32_t)(value & 0xffffffu);
                    if (((value >> 24) & 0x7ffffffu) || ordinal >= nimports)
                        goto cleanup;
                    bound[ordinal] = 1;
                }
                unsigned next = (unsigned)((value >> 51) & 0xfff);
                if (!next)
                    break;
                cursor += (uint64_t)next * 4;
            }
        }
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        symbol->linked_import = 0;
    for (uint32_t i = 0; i < nimports; ++i) {
        uint32_t entry = native_u32(fixups + imports + (size_t)i * 4);
        uint32_t offset = entry >> 9;
        if (offset >= fixups_size - strings ||
            !memchr(fixups + strings + offset, 0, fixups_size - strings - offset))
            goto cleanup;
        const char *name = (const char *)fixups + strings + offset;
        /* A valid dependency name alone cannot prove where this import
           binds. Require a live, strong binding in the selected SDK export
           set or a matching declared vendor import below. */
        int verified = 0;
        if (checked_archives) {
            unsigned ordinal = entry & 0x1ffu;
            if (!ordinal || ordinal > dylib_ordinal || !bound[i]) goto cleanup;
            const MacSdkStub *provider = by_ordinal[ordinal];
            if (provider) {
                if (!bsearch(name, provider->exports, provider->count,
                             sizeof(*provider->exports), mac_sdk_compare_import)) goto cleanup;
                verified = 1;
            }
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if ((symbol->called || symbol->mac_static) && matches(name, symbol->name)) {
                if (symbol->mac_static || symbol->mac_provider >= library_count ||
                    (entry & 0x1ffu) != dependencies[symbol->mac_provider] || !bound[i])
                    goto cleanup;
                symbol->linked_import = 1;
                verified = 1;
            }
        if (checked_archives && !verified) goto cleanup;
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (symbol->called && !symbol->mac_static && !symbol->linked_import)
            goto cleanup;
    ok = 1;
cleanup:
    free(bound);
    free(dependencies);
    return ok;
}

int meo_verify_macos_native_image(const char *path, MacNativeSnapshots *snapshots, int library) {
    FILE *file = fopen(path, "rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length &&
             verify_image(data, (size_t)length, snapshots, library);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify native imports and dependencies in macOS image\n", stderr);
    return ok;
}

int meo_verify_macos_library_exports(const char *path, NativeSymbol *symbols, const char *install_name) {
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned cpu = 0x0100000cu;
#elif defined(__x86_64__)
    const unsigned cpu = 0x01000007u;
#else
    fputs("unsupported macOS architecture\n", stderr);
    return 0;
#endif
    FILE *file = fopen(path, "rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length &&
             native_verify_macho_dylib_exports(data, (size_t)length, cpu, symbols, install_name);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify macOS library exports\n", stderr);
    return ok;
}
