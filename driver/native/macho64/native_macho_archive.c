#include "../archive/archive_view.h"
#include "native_macho_archive.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t header, offset, size;
    int indexed;
} MacArchiveMember;

typedef struct {
    MacArchiveMember *members;
    size_t count;
    const unsigned char *entries, *strings;
    size_t entry_count, string_size;
} MacArchive;

typedef struct {
    uint64_t address, size;
    int executable;
} MacObjectSection;

static size_t member_number(const MacArchiveMember *members, size_t count, uint32_t offset) {
    size_t low = 0, high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (members[middle].header < offset)
            low = middle + 1;
        else
            high = middle;
    }
    return low < count && members[low].header == offset ? low : SIZE_MAX;
}

static int indexed(const unsigned char *entries, size_t count, const unsigned char *strings,
                   const char *name, size_t member) {
    size_t matches = 0;
    for (size_t i = 0; i < count; ++i) {
        const unsigned char *entry = entries + i * 8;
        if (!strcmp((const char *)strings + native_u32(entry), name)) {
            if (native_u32(entry + 4) != member || ++matches > 1)
                return 0;
        }
    }
    return matches == 1;
}

static int inspect_archive_object(const unsigned char *data, size_t size, unsigned cpu, size_t member,
                          const unsigned char *entries, size_t count, const unsigned char *strings,
                          int has_index_entry, NativeSymbol *symbols) {
    if (size < 32 || native_u32(data) != 0xfeedfacf || native_u32(data + 4) != cpu ||
        (native_u32(data + 8) & 0x00ffffffu) != (cpu == 0x01000007u ? 3u : 0u) ||
        native_u32(data + 12) != 1)
        return 0;
    uint32_t commands = native_u32(data + 16), bytes = native_u32(data + 20);
    if (commands > bytes / 8 || !native_in_range(size, 32, bytes))
        return 0;
    size_t position = 32, end = 32 + (size_t)bytes;
    const unsigned char *symtab = NULL;
    MacObjectSection sections[256] = {{0}};
    unsigned section_count = 0, platform = 0;
    int empty_without_symtab = 1;
    for (uint32_t i = 0; i < commands; ++i) {
        if (end - position < 8)
            return 0;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            return 0;
        if (kind == 0x19) {
            if (length < 72)
                return 0;
            uint32_t nsections = native_u32(command + 64);
            if (nsections > (length - 72) / 80 || nsections > 255 - section_count)
                return 0;
            for (uint32_t j = 0; j < nsections; ++j) {
                const unsigned char *section = command + 72 + (size_t)j * 80;
                uint64_t address = native_u64(section + 32), span = native_u64(section + 40);
                uint32_t offset = native_u32(section + 48), flags = native_u32(section + 64);
                if (span || native_u32(section + 60))
                    empty_without_symtab = 0;
                int executable = (flags & 0x80000400u) != 0;
                if (span > UINT64_MAX - address ||
                    (executable && ((flags & 0xffu) || offset < end ||
                                    !native_in_range(size, offset, span))))
                    return 0;
                sections[++section_count] = (MacObjectSection){address, span, executable};
            }
        } else if (kind == 2) {
            if (symtab || length != 24)
                return 0;
            symtab = command;
        } else if (kind == 0x32) {
            if (length < 24)
                return 0;
            unsigned target = native_u32(command + 8);
            unsigned bit = target == 1 ? 1u : target == 6 ? 2u : 0u;
            if (!bit || (platform & bit) || (length - 24) % 8 ||
                native_u32(command + 20) != (length - 24) / 8)
                return 0;
            platform |= bit;
        } else if (kind == 0x24) {
            if (length != 16 || (platform & 1))
                return 0;
            platform |= 1;
        } else if (kind == 0x25 || kind == 0x2f || kind == 0x30) {
            return 0;
        } else {
            empty_without_symtab = 0;
        }
        position += length;
    }
    if (position != end || !(platform & 1))
        return 0;
    if (!symtab) {
        return empty_without_symtab && !has_index_entry;
    }
    uint32_t offset = native_u32(symtab + 8), nsyms = native_u32(symtab + 12);
    uint32_t stroff = native_u32(symtab + 16), strsize = native_u32(symtab + 20);
    if (!native_in_range(size, offset, (uint64_t)nsyms * 16) ||
        !native_in_range(size, stroff, strsize))
        return 0;
    for (uint32_t i = 0; i < nsyms; ++i) {
        const unsigned char *entry = data + offset + (size_t)i * 16;
        uint32_t name_offset = native_u32(entry);
        if (name_offset >= strsize)
            return 0;
        const char *name = (const char *)data + stroff + name_offset;
        if (!memchr(name, 0, strsize - name_offset))
            return 0;
        unsigned type = entry[4], section = entry[5];
        if ((type & 0xe0) || !(type & 1) || !(type & 0x0e) ||
            *name != '_' || !native_matches_symbol(symbols, name + 1))
            continue;
        uint64_t address = native_u64(entry + 8);
        int function = (type & 0x1f) == 0x0f && !(native_u16(entry + 6) & 0x80) &&
                       section && section <= section_count && sections[section].executable &&
                       address >= sections[section].address &&
                       address - sections[section].address < sections[section].size;
        if (!function || !indexed(entries, count, strings, name, member))
            return 0;
        if (!native_record_definition(symbols, name + 1, 1))
            return 0;
    }
    return 1;
}

static int parse_archive(const unsigned char *data, size_t size, MacArchive *archive) {
    MacArchiveMember *members = NULL;
    size_t count = 0, capacity = 0, index_offset = 0, index_size = 0;
    int ok = 0;
    if (size < 8 || memcmp(data, "!<arch>\n", 8))
        return 0;
    for (size_t pos = 8; pos < size;) {
        size_t bytes, name_bytes, next;
        if (!ar_header_view(data, size, pos, 0, &bytes, &next) ||
            memcmp(data + pos, "#1/", 3) || !ar_decimal(data + pos + 3, 13, &name_bytes) ||
            !name_bytes || name_bytes > bytes)
            goto cleanup;
        size_t offset = pos + 60;
        const unsigned char *terminator = memchr(data + offset, 0, name_bytes);
        size_t name_length = terminator ? (size_t)(terminator - (data + offset)) : name_bytes;
        if (!name_length)
            goto cleanup;
        for (size_t i = name_length; i < name_bytes; ++i)
            if (data[offset + i])
                goto cleanup;
        int index = (name_length == 9 && !memcmp(data + offset, "__.SYMDEF", 9)) ||
                    (name_length == 16 && !memcmp(data + offset, "__.SYMDEF SORTED", 16));
        if (index) {
            if (index_offset || pos != 8)
                goto cleanup;
            index_offset = offset + name_bytes;
            index_size = bytes - name_bytes;
        } else {
            if (!index_offset)
                goto cleanup;
            if (count == capacity) {
                if (capacity > SIZE_MAX / 2 / sizeof(*members))
                    goto cleanup;
                capacity = capacity ? capacity * 2 : 16;
                MacArchiveMember *grown = realloc(members, capacity * sizeof(*members));
                if (!grown)
                    goto cleanup;
                members = grown;
            }
            members[count++] = (MacArchiveMember){pos, offset + name_bytes, bytes - name_bytes, 0};
        }
        pos = next;
    }
    if (!index_offset || index_size < 8)
        goto cleanup;
    const unsigned char *table = data + index_offset;
    uint32_t entry_bytes = native_u32(table);
    if ((entry_bytes & 7) || !native_in_range(index_size, 4, (uint64_t)entry_bytes + 4))
        goto cleanup;
    uint32_t string_bytes = native_u32(table + 4 + entry_bytes);
    if (!native_in_range(index_size, (uint64_t)entry_bytes + 8, string_bytes))
        goto cleanup;
    const unsigned char *entries = table + 4, *strings = table + 8 + entry_bytes;
    size_t entry_count = entry_bytes / 8;
    for (size_t i = 0; i < entry_count; ++i) {
        const unsigned char *entry = entries + i * 8;
        uint32_t offset = native_u32(entry);
        size_t member = member_number(members, count, native_u32(entry + 4));
        if (offset >= string_bytes || (offset && strings[offset - 1]) ||
            !memchr(strings + offset, 0, string_bytes - offset) || !strings[offset] ||
            member == SIZE_MAX)
            goto cleanup;
        members[member].indexed = 1;
    }
    archive->members = members;
    archive->count = count;
    archive->entries = entries;
    archive->strings = strings;
    archive->entry_count = entry_count;
    archive->string_size = string_bytes;
    members = NULL;
    ok = 1;
cleanup:
    free(members);
    return ok;
}

static int inspect_named_archive(const unsigned char *data, unsigned cpu, const MacArchive *archive) {
    if (archive->count > UINT32_MAX)
        return 0;
    for (size_t i = 0; i < archive->count; ++i) {
        const MacArchiveMember *member = &archive->members[i];
        size_t name_size = member->offset - member->header - 60;
        const unsigned char *name = data + member->header + 60;
        const unsigned char *terminator = memchr(name, 0, name_size);
        size_t length = terminator ? (size_t)(terminator - name) : name_size;
        char expected[sizeof("meo_m_00000000.o")];
        int written = snprintf(expected, sizeof(expected), "meo_m_%08x.o", (unsigned)i);
        if (written != (int)sizeof(expected) - 1 || length != (size_t)written ||
            memcmp(name, expected, length) ||
            !inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                    archive->entries, archive->entry_count, archive->strings,
                                    member->indexed, NULL))
            return 0;
    }
    return 1;
}

int native_inspect_macho_archive(const unsigned char *data, size_t size, unsigned cpu,
                                 NativeSymbol *symbols) {
    MacArchive archive = {0};
    if (!parse_archive(data, size, &archive))
        return 0;
    int ok = 1;
    for (size_t i = 0; ok && i < archive.count; ++i)
        ok = inspect_archive_object(data + archive.members[i].offset, archive.members[i].size,
                                    cpu, archive.members[i].header, archive.entries,
                                    archive.entry_count, archive.strings, archive.members[i].indexed, symbols);
    free(archive.members);
    return ok;
}

typedef struct {
    const char *name;
    size_t header;
    int seen;
} ThinDefinition;

typedef struct {
    ThinDefinition *definitions;
    size_t count, header;
} ThinIndex;

static int compare_definitions(const void *a, const void *b) {
    return strcmp(((const ThinDefinition *)a)->name, ((const ThinDefinition *)b)->name);
}

static int collect_object_references(const unsigned char *data, NativeSymbol *symbols,
                                     unsigned *references, int record, const ThinIndex *thin) {
    size_t position = 32;
    const unsigned char *symtab = NULL;
    unsigned sections = 0;
    for (uint32_t i = 0; i < native_u32(data + 16); ++i) {
        const unsigned char *command = data + position;
        if (native_u32(command) == 2)
            symtab = command;
        if (native_u32(command) == 0x19)
            sections += native_u32(command + 64);
        position += native_u32(command + 4);
    }
    if (!symtab)
        return 1;
    uint32_t offset = native_u32(symtab + 8), nsyms = native_u32(symtab + 12);
    uint32_t stroff = native_u32(symtab + 16), strsize = native_u32(symtab + 20);
    for (uint32_t i = 0; i < nsyms; ++i) {
        const unsigned char *entry = data + offset + (size_t)i * 16;
        unsigned type = entry[4], kind = type & 0x0eu;
        if ((type & 0xe0u) || !(type & 1u))
            continue;
        const char *name = (const char *)data + stroff + native_u32(entry);
        const char *target = NULL;
        uint64_t value = native_u64(entry + 8);
        unsigned flags;
        if (kind == 0) {
            if (entry[5])
                return 0;
            flags = value ? NATIVE_MACHO_REF_DEFINITION :
                    (native_u16(entry + 6) & 0x40u) ? NATIVE_MACHO_REF_WEAK : NATIVE_MACHO_REF_STRONG;
        } else if (kind == 0x0a) {
            if (entry[5] || value >= strsize ||
                !memchr(data + stroff + (size_t)value, 0, strsize - (size_t)value))
                return 0;
            target = (const char *)data + stroff + (size_t)value;
            if (!*target)
                return 0;
            flags = NATIVE_MACHO_REF_DEFINITION | NATIVE_MACHO_REF_INDIRECT;
        } else if (kind == 2 || kind == 0x0e) {
            flags = NATIVE_MACHO_REF_DEFINITION;
        } else {
            return 0;
        }
        if (thin && (flags & NATIVE_MACHO_REF_DEFINITION)) {
            ThinDefinition key = {name, 0, 0};
            ThinDefinition *definition = bsearch(&key, thin->definitions, thin->count,
                                                  sizeof(key), compare_definitions);
            if (!definition || definition->seen || definition->header != thin->header ||
                (kind == 0x0e && (!entry[5] || entry[5] > sections)) ||
                (kind == 2 && entry[5]))
                return 0;
            definition->seen = 1;
        }
        if (!record)
            continue;
        size_t index = 0;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
            if (*name == '_' && !strcmp(name + 1, symbol->name))
                references[index] |= flags;
            if (target && *target == '_' && !strcmp(target + 1, symbol->name))
                references[index] |= NATIVE_MACHO_REF_INDIRECT;
        }
    }
    return 1;
}

static int valid_reference_symbols(NativeSymbol *symbols, unsigned *references, size_t symbol_count) {
    size_t count = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->name || count == symbol_count)
            return 0;
        ++count;
    }
    return count == symbol_count && (!count || references);
}

int native_macho_collect_references(const unsigned char *data, size_t size, unsigned cpu,
                                    NativeSymbol *symbols, unsigned *references, size_t symbol_count) {
    MacArchive archive = {0};
    MacArchiveMember object = {0, 0, size, 0};
    int is_archive = data && size >= 8 && !memcmp(data, "!<arch>\n", 8), ok = 0;
    if (!data || !valid_reference_symbols(symbols, references, symbol_count) ||
        (cpu != 0x0100000cu && cpu != 0x01000007u))
        return 0;
    if (is_archive) {
        if (!parse_archive(data, size, &archive))
            return 0;
    } else {
        archive.members = &object;
        archive.count = 1;
    }
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        const unsigned char *input = data + member->offset;
        if (!inspect_archive_object(input, member->size, cpu, member->header, archive.entries,
                                    archive.entry_count, archive.strings, member->indexed, NULL) ||
            !collect_object_references(input, symbols, references, 0, NULL))
            goto cleanup;
    }
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        if (!collect_object_references(data + member->offset, symbols, references, 1, NULL))
            goto cleanup;
    }
    ok = 1;
cleanup:
    if (is_archive)
        free(archive.members);
    return ok;
}

int native_macho_collect_selected_member_references(const unsigned char *data, size_t size, unsigned cpu,
                                                     const unsigned char *selected, size_t selected_size,
                                                     NativeSymbol *symbols, unsigned *references,
                                                     size_t symbol_count) {
    MacArchive archive = {0};
    int ok = 0;
    if (!data || !valid_reference_symbols(symbols, references, symbol_count) ||
        (cpu != 0x0100000cu && cpu != 0x01000007u) || !parse_archive(data, size, &archive))
        return 0;
    if (selected_size != archive.count || (selected_size && !selected) ||
        !inspect_named_archive(data, cpu, &archive))
        goto cleanup;
    for (size_t i = 0; i < archive.count; ++i) {
        if (selected[i] > 1 ||
            (selected[i] && !collect_object_references(data + archive.members[i].offset,
                                                        symbols, references, 0, NULL)))
            goto cleanup;
    }
    for (size_t i = 0; i < archive.count; ++i)
        if (selected[i] && !collect_object_references(data + archive.members[i].offset,
                                                       symbols, references, 1, NULL))
            goto cleanup;
    ok = 1;
cleanup:
    free(archive.members);
    return ok;
}

int native_macho_collect_provider_references(const unsigned char *data, size_t size, unsigned cpu,
                                             const NativeSymbol *provider, NativeSymbol *symbols,
                                             unsigned *references, size_t symbol_count) {
    MacArchive archive = {0};
    size_t owner = SIZE_MAX;
    int ok = 0;
    if (!data || !provider || !provider->name || !*provider->name ||
        (cpu != 0x0100000cu && cpu != 0x01000007u) || !parse_archive(data, size, &archive))
        return 0;
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        NativeSymbol probe = {0};
        probe.name = provider->name;
        if (!inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                    archive.entries, archive.entry_count, archive.strings,
                                    member->indexed, &probe))
            goto cleanup;
        if (probe.local_definitions) {
            if (probe.local_definitions != 1 || owner != SIZE_MAX)
                goto cleanup;
            owner = i;
        }
    }
    if (owner != SIZE_MAX) {
        const MacArchiveMember *member = &archive.members[owner];
        ok = native_macho_collect_references(data + member->offset, member->size, cpu,
                                             symbols, references, symbol_count);
    }
cleanup:
    free(archive.members);
    return ok;
}

int native_macho_collect_member_references(const unsigned char *data, size_t size, unsigned cpu,
                                           size_t member_index, NativeSymbol *symbols,
                                           unsigned *references, size_t symbol_count) {
    MacArchive archive = {0};
    int ok = 0;
    if (!data || (cpu != 0x0100000cu && cpu != 0x01000007u) || !parse_archive(data, size, &archive))
        return 0;
    if (member_index >= archive.count)
        goto cleanup;
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        if (!inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                    archive.entries, archive.entry_count, archive.strings,
                                    member->indexed, NULL))
            goto cleanup;
    }
    const MacArchiveMember *member = &archive.members[member_index];
    ok = native_macho_collect_references(data + member->offset, member->size, cpu,
                                         symbols, references, symbol_count);
cleanup:
    free(archive.members);
    return ok;
}

typedef struct {
    size_t offset, size;
} MacObjectRange;

static void object_put_u32(unsigned char *data, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        data[i] = (unsigned char)(value >> (i * 8));
}

static int witness_identifier(const char *name) {
    if (!name || !*name)
        return 0;
    for (const unsigned char *c = (const unsigned char *)name; *c; ++c)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '_'))
            return 0;
    return 1;
}

static int object_range(MacObjectRange *ranges, size_t *count, size_t capacity,
                        size_t size, size_t header_end, uint64_t offset, uint64_t length) {
    if (!length)
        return 1;
    if (offset < header_end || !native_in_range(size, offset, length) || *count == capacity)
        return 0;
    size_t start = (size_t)offset, bytes = (size_t)length;
    for (size_t i = 0; i < *count; ++i)
        if (start < ranges[i].offset + ranges[i].size && ranges[i].offset < start + bytes)
            return 0;
    ranges[(*count)++] = (MacObjectRange){start, bytes};
    return 1;
}

static int mark_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                               const char *provider, const char *witness, int local,
                               unsigned char **result, size_t *result_size) {
    MacObjectRange ranges[514], relocations[255];
    size_t range_count = 0, relocation_count = 0, section_count = 0;
    size_t symtab = 0, dysymtab = 0, platform = 0;
    unsigned char *output = NULL;
    char *provider_name = NULL;
    int ok = 0;
    if (!result || !result_size)
        return 0;
    *result = NULL;
    *result_size = 0;
    if (!data || !witness_identifier(provider) || !witness_identifier(witness) ||
        !strcmp(provider, witness) || (cpu != 0x0100000cu && cpu != 0x01000007u) ||
        size < 32 || size > UINT32_MAX || native_u32(data) != 0xfeedfacf ||
        native_u32(data + 4) != cpu || native_u32(data + 12) != 1)
        return 0;
    uint32_t commands = native_u32(data + 16), bytes = native_u32(data + 20);
    if (commands > bytes / 8 || !native_in_range(size, 32, bytes))
        return 0;
    size_t end = 32 + (size_t)bytes, position = 32;
    for (uint32_t i = 0; i < commands; ++i) {
        if (end - position < 8)
            goto cleanup;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            goto cleanup;
        if (kind == 0x19) {
            if (length < 72)
                goto cleanup;
            uint32_t sections = native_u32(command + 64);
            if (sections > 255 - section_count || sections != (length - 72) / 80 ||
                (length - 72) % 80)
                goto cleanup;
            section_count += sections;
            for (uint32_t j = 0; j < sections; ++j) {
                const unsigned char *section = command + 72 + (size_t)j * 80;
                uint64_t span = native_u64(section + 40);
                uint32_t offset = native_u32(section + 48), reloc = native_u32(section + 56);
                uint32_t nreloc = native_u32(section + 60), type = native_u32(section + 64) & 0xffu;
                int zerofill = type == 1 || type == 0xc || type == 0x12;
                if ((type != 0 && type != 1 && type != 2 && type != 3 && type != 4 &&
                     type != 0xb && type != 0xc && type != 0xe && type != 0x12) ||
                    (!zerofill && !object_range(ranges, &range_count, 514, size, end, offset, span)) ||
                    (zerofill && nreloc) ||
                    !object_range(ranges, &range_count, 514, size, end, reloc, (uint64_t)nreloc * 8))
                    goto cleanup;
                if (nreloc)
                    relocations[relocation_count++] = (MacObjectRange){reloc, (size_t)nreloc * 8};
            }
        } else if (kind == 2) {
            if (symtab || length != 24)
                goto cleanup;
            symtab = position;
        } else if (kind == 0xb) {
            if (dysymtab || length != 80)
                goto cleanup;
            dysymtab = position;
            for (size_t field = 32; field < 80; field += 4)
                if (native_u32(command + field))
                    goto cleanup;
        } else if (kind == 0x32 || kind == 0x24) {
            if (platform++)
                goto cleanup;
        } else if (kind == 0x29) {
            if (length != 16 ||
                !object_range(ranges, &range_count, 514, size, end,
                              native_u32(command + 8), native_u32(command + 12)))
                goto cleanup;
        } else {
            goto cleanup;
        }
        position += length;
    }
    if (position != end || !symtab || !dysymtab || !platform)
        goto cleanup;
    uint32_t symoff = native_u32(data + symtab + 8), nsyms = native_u32(data + symtab + 12);
    uint32_t stroff = native_u32(data + symtab + 16), strsize = native_u32(data + symtab + 20);
    uint32_t locals = native_u32(data + dysymtab + 12);
    uint32_t external = native_u32(data + dysymtab + 16), definitions = native_u32(data + dysymtab + 20);
    uint32_t undefined = native_u32(data + dysymtab + 24), nundefined = native_u32(data + dysymtab + 28);
    if (native_u32(data + dysymtab + 8) || locals != external ||
        (uint64_t)external + definitions != undefined || (uint64_t)undefined + nundefined != nsyms ||
        nsyms >= 0xffffffu ||
        !object_range(ranges, &range_count, 514, size, end, symoff, (uint64_t)nsyms * 16) ||
        !object_range(ranges, &range_count, 514, size, end, stroff, strsize))
        goto cleanup;
    size_t provider_length = strlen(provider), witness_length = strlen(witness);
    if (provider_length > SIZE_MAX - 2 || witness_length > UINT32_MAX - 2 ||
        strsize > UINT32_MAX - witness_length - 2 ||
        !(provider_name = malloc(provider_length + 2)))
        goto cleanup;
    provider_name[0] = '_';
    memcpy(provider_name + 1, provider, provider_length + 1);
    unsigned char index_entry[8] = {0};
    NativeSymbol symbol = {0};
    symbol.name = provider_name + 1;
    if (!inspect_archive_object(data, size, cpu, 0, index_entry, 1,
                                (const unsigned char *)provider_name, 1, &symbol) ||
        symbol.local_definitions != 1)
        goto cleanup;
    size_t target = SIZE_MAX;
    for (uint32_t i = 0; i < nsyms; ++i) {
        const unsigned char *entry = data + symoff + (size_t)i * 16;
        uint32_t offset = native_u32(entry);
        if (offset >= strsize || !memchr(data + stroff + offset, 0, strsize - offset))
            goto cleanup;
        unsigned type = entry[4];
        if (i < external) {
            if (!(type & 0xe0) && (type & 1))
                goto cleanup;
        } else if ((type & 0xe0) || !(type & 1) ||
                   (i < undefined ? !(type & 0x0e) : (type & 0x0e))) {
            goto cleanup;
        }
        const char *name = (const char *)data + stroff + offset;
        if (name[0] == '_' && !strcmp(name + 1, witness))
            goto cleanup;
        if (!strcmp(name, provider_name) && i >= external && i < undefined &&
            (entry[4] & 0x1f) == 0x0f) {
            if (target != SIZE_MAX)
                goto cleanup;
            target = i;
        }
    }
    if (target == SIZE_MAX)
        goto cleanup;
    uint32_t insertion = local ? external : undefined;
    for (size_t i = 0; i < relocation_count; ++i) {
        for (size_t j = 0; j < relocations[i].size; j += 8) {
            const unsigned char *entry = data + relocations[i].offset + j;
            uint32_t address = native_u32(entry), info = native_u32(entry + 4);
            if ((address & 0x80000000u) ||
                ((info & 0x08000000u) && (info & 0xffffffu) >= nsyms))
                goto cleanup;
        }
    }
    size_t aligned = (size + 7) & ~(size_t)7;
    uint64_t total = (uint64_t)aligned + ((uint64_t)nsyms + 1) * 16 + strsize + witness_length + 2;
    if (aligned < size || total > UINT32_MAX || total > SIZE_MAX ||
        !(output = calloc(1, (size_t)total)))
        goto cleanup;
    memcpy(output, data, size);
    for (size_t i = 0; i < relocation_count; ++i) {
        for (size_t j = 0; j < relocations[i].size; j += 8) {
            unsigned char *entry = output + relocations[i].offset + j + 4;
            uint32_t info = native_u32(entry), index = info & 0xffffffu;
            if ((info & 0x08000000u) && index >= insertion)
                object_put_u32(entry, (info & 0xff000000u) | (index + 1));
        }
    }
    unsigned char *new_symbols = output + aligned;
    memcpy(new_symbols, data + symoff, (size_t)insertion * 16);
    unsigned char *alias = new_symbols + (size_t)insertion * 16;
    memcpy(alias, data + symoff + target * 16, 16);
    object_put_u32(alias, strsize);
    if (local)
        alias[4] &= (unsigned char)~1u;
    alias[7] |= 0x02;
    memcpy(alias + 16, data + symoff + (size_t)insertion * 16, (size_t)(nsyms - insertion) * 16);
    size_t new_strings = aligned + ((size_t)nsyms + 1) * 16;
    memcpy(output + new_strings, data + stroff, strsize);
    output[new_strings + strsize] = '_';
    memcpy(output + new_strings + strsize + 1, witness, witness_length + 1);
    object_put_u32(output + symtab + 8, (uint32_t)aligned);
    object_put_u32(output + symtab + 12, nsyms + 1);
    object_put_u32(output + symtab + 16, (uint32_t)new_strings);
    object_put_u32(output + symtab + 20, strsize + (uint32_t)witness_length + 2);
    if (local) {
        object_put_u32(output + dysymtab + 12, locals + 1);
        object_put_u32(output + dysymtab + 16, external + 1);
    } else {
        object_put_u32(output + dysymtab + 20, definitions + 1);
    }
    object_put_u32(output + dysymtab + 24, undefined + 1);
    *result = output;
    *result_size = (size_t)total;
    output = NULL;
    ok = 1;
cleanup:
    free(output);
    free(provider_name);
    return ok;
}

int native_mark_macho_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                                     const char *provider, const char *witness,
                                     unsigned char **result, size_t *result_size) {
    return mark_witness_object(data, size, cpu, provider, witness, 0, result, result_size);
}

int native_mark_macho_local_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                                           const char *provider, const char *witness,
                                           unsigned char **result, size_t *result_size) {
    return mark_witness_object(data, size, cpu, provider, witness, 1, result, result_size);
}

static size_t archive_member_number(const MacArchive *archive, uint32_t offset) {
    return member_number(archive->members, archive->count, offset);
}

static int archive_witness_names_available(const unsigned char *data, const MacArchive *archive,
                                           const char *const *witnesses, size_t count) {
    for (size_t i = 0; i < archive->entry_count; ++i) {
        const char *name = (const char *)archive->strings + native_u32(archive->entries + i * 8);
        for (size_t j = 0; j < count; ++j)
            if (*name == '_' && !strcmp(name + 1, witnesses[j]))
                return 0;
    }
    for (size_t i = 0; i < archive->count; ++i) {
        const unsigned char *object = data + archive->members[i].offset;
        size_t position = 32;
        for (uint32_t j = 0; j < native_u32(object + 16); ++j) {
            const unsigned char *command = object + position;
            if (native_u32(command) == 2) {
                uint32_t symoff = native_u32(command + 8), nsyms = native_u32(command + 12);
                uint32_t stroff = native_u32(command + 16);
                for (uint32_t k = 0; k < nsyms; ++k) {
                    const char *name = (const char *)object + stroff +
                                       native_u32(object + symoff + (size_t)k * 16);
                    for (size_t n = 0; n < count; ++n)
                        if (*name == '_' && !strcmp(name + 1, witnesses[n]))
                            return 0;
                }
            }
            position += native_u32(command + 4);
        }
    }
    return 1;
}

int native_macho_witness_names_available(const unsigned char *data, size_t size, unsigned cpu,
                                         const char *const *witnesses, size_t witness_count) {
    MacArchive archive = {0};
    MacArchiveMember object = {0, 0, size, 0};
    int is_archive = data && size >= 8 && !memcmp(data, "!<arch>\n", 8);
    int ok = 0;
    if (!data || !witnesses || !witness_count || (cpu != 0x0100000cu && cpu != 0x01000007u))
        return 0;
    for (size_t i = 0; i < witness_count; ++i) {
        if (!witness_identifier(witnesses[i]))
            return 0;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(witnesses[i], witnesses[j]))
                return 0;
    }
    if (is_archive) {
        if (!parse_archive(data, size, &archive))
            return 0;
    } else {
        archive.members = &object;
        archive.count = 1;
    }
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        if (!inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                    archive.entries, archive.entry_count, archive.strings, member->indexed, NULL))
            goto cleanup;
    }
    ok = archive_witness_names_available(data, &archive, witnesses, witness_count);
cleanup:
    if (is_archive)
        free(archive.members);
    return ok;
}

static int archive_write_size(unsigned char *header, size_t size) {
    char field[32];
    int length = snprintf(field, sizeof(field), "%zu", size);
    if (length < 1 || length > 10)
        return 0;
    memset(header + 48, ' ', 10);
    memcpy(header + 48, field, (size_t)length);
    return 1;
}

static int archive_write_name_size(unsigned char *header, size_t size) {
    char field[32];
    int length = snprintf(field, sizeof(field), "#1/%zu", size);
    if (length < 4 || length > 16)
        return 0;
    memset(header, ' ', 16);
    memcpy(header, field, (size_t)length);
    return 1;
}

typedef struct {
    unsigned char *owned;
    size_t size;
} MacArchivePayload;

static void free_payloads(MacArchivePayload *payloads, size_t count) {
    if (payloads)
        for (size_t i = 0; i < count; ++i)
            free(payloads[i].owned);
    free(payloads);
}

static void init_archive_header(unsigned char *header) {
    memset(header, ' ', 60);
    header[16] = header[28] = header[34] = header[40] = '0';
    header[58] = '`';
    header[59] = '\n';
}

static int pack_archive(const unsigned char *data, MacArchive archive, const MacArchivePayload *payloads,
                        const size_t *owners, const char *const *witnesses, size_t witness_count,
                        int name_members, unsigned char **result, size_t *result_size);

static int mark_witness_archive(const unsigned char *data, size_t size, unsigned cpu,
                                NativeSymbol *symbols, const char *const *witnesses,
                                size_t witness_count, int local, int name_members,
                                unsigned char **result, size_t *result_size) {
    MacArchive archive = {0};
    MacArchivePayload *payloads = NULL;
    size_t *owners = NULL;
    NativeSymbol **providers = NULL;
    int ok = 0;
    if (!result || !result_size)
        return 0;
    *result = NULL;
    *result_size = 0;
    if (!data || (!name_members && (!witnesses || !witness_count)) ||
        (witness_count && !witnesses) ||
        witness_count > SIZE_MAX / sizeof(*providers) || witness_count > SIZE_MAX / sizeof(*owners) ||
        !parse_archive(data, size, &archive))
        goto cleanup;
    if (archive.count > UINT32_MAX || archive.count > SIZE_MAX / sizeof(*payloads) ||
        !(payloads = calloc(archive.count ? archive.count : 1, sizeof(*payloads))) ||
        (witness_count && (!(owners = malloc(witness_count * sizeof(*owners))) ||
                           !(providers = malloc(witness_count * sizeof(*providers))))))
        goto cleanup;
    size_t n = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (n == witness_count || !witness_identifier(symbol->name) ||
            !witness_identifier(witnesses[n]))
            goto cleanup;
        for (size_t i = 0; i < n; ++i)
            if (!strcmp(symbol->name, providers[i]->name) ||
                !strcmp(witnesses[n], witnesses[i]) ||
                !strcmp(symbol->name, witnesses[i]) || !strcmp(witnesses[n], providers[i]->name))
                goto cleanup;
        if (!strcmp(symbol->name, witnesses[n]))
            goto cleanup;
        providers[n] = symbol;
        owners[n++] = SIZE_MAX;
    }
    if (n != witness_count)
        goto cleanup;
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        if (!inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                    archive.entries, archive.entry_count, archive.strings, member->indexed, NULL))
            goto cleanup;
        payloads[i].size = member->size;
    }
    if (witness_count && !archive_witness_names_available(data, &archive, witnesses, witness_count))
        goto cleanup;
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        for (size_t j = 0; j < witness_count; ++j) {
            NativeSymbol probe = {0};
            probe.name = providers[j]->name;
            if (!inspect_archive_object(data + member->offset, member->size, cpu, member->header,
                                        archive.entries, archive.entry_count, archive.strings,
                                        member->indexed, &probe))
                goto cleanup;
            if (!probe.local_definitions)
                continue;
            if (probe.local_definitions != 1 || owners[j] != SIZE_MAX)
                goto cleanup;
            unsigned char *next = NULL;
            size_t next_size = 0;
            const unsigned char *current = payloads[i].owned ? payloads[i].owned : data + member->offset;
            if (!mark_witness_object(current, payloads[i].size, cpu, providers[j]->name,
                                     witnesses[j], local, &next, &next_size))
                goto cleanup;
            free(payloads[i].owned);
            payloads[i] = (MacArchivePayload){next, next_size};
            owners[j] = i;
        }
    }
    for (size_t i = 0; i < witness_count; ++i)
        if (owners[i] == SIZE_MAX)
            goto cleanup;
    ok = pack_archive(data, archive, payloads, owners, witnesses, local ? 0 : witness_count,
                      name_members, result, result_size);
cleanup:
    free_payloads(payloads, archive.count);
    free(owners);
    free(providers);
    free(archive.members);
    return ok;
}

/* Use the same layout when preflighting external sizes and writing bytes.
   The index has a 16-byte name and two 32-bit size fields. */
static uint64_t archive_first_member(uint64_t count, uint64_t strings) {
    return 8 + 60 + 16 + 8 + count * 8 + ((strings + 3) & ~(uint64_t)3);
}

static int archive_add_member(uint64_t *total, size_t length, size_t bytes, size_t *name_size) {
    if (*total > UINT32_MAX || length > UINT32_MAX || bytes > UINT32_MAX)
        return 0;
    uint64_t padded = length + ((8 - ((*total + 60 + length) & 7)) & 7);
    *total += 60 + padded + bytes + (bytes & 1);
    if (*total > UINT32_MAX)
        return 0;
    if (name_size)
        *name_size = (size_t)padded;
    return 1;
}

/* Thin inputs have no BSD headers to preserve. All payloads are owned in
   that case and only canonical names, never external paths, are emitted. */
static int pack_archive(const unsigned char *data, MacArchive archive, const MacArchivePayload *payloads,
                        const size_t *owners, const char *const *witnesses, size_t witness_count,
                        int name_members, unsigned char **result, size_t *result_size) {
    unsigned char *output = NULL;
    size_t *offsets = NULL, *names = NULL;
    int ok = 0;
    if (archive.count > SIZE_MAX / sizeof(*offsets) ||
        !(offsets = calloc(archive.count ? archive.count : 1, sizeof(*offsets))) ||
        !(names = calloc(archive.count ? archive.count : 1, sizeof(*names))))
        goto cleanup;
    uint64_t string_size = archive.string_size;
    for (size_t i = 0; i < witness_count; ++i) {
        size_t length = strlen(witnesses[i]);
        if (length > UINT32_MAX - 5 || string_size > UINT32_MAX - 5 - length)
            goto cleanup;
        string_size += length + 2;
    }
    string_size = (string_size + 3) & ~(uint64_t)3;
    uint64_t count = (uint64_t)archive.entry_count + witness_count;
    if (count > UINT32_MAX / 8)
        goto cleanup;
    uint64_t total = archive_first_member(count, string_size);
    uint64_t index_size = total - 8 - 60;
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        size_t name_length = sizeof("meo_m_00000000.o") - 1;
        if (!name_members) {
            size_t old_name_size = member->offset - member->header - 60;
            const unsigned char *name = data + member->header + 60;
            const unsigned char *terminator = memchr(name, 0, old_name_size);
            name_length = terminator ? (size_t)(terminator - name) : old_name_size;
        }
        offsets[i] = (size_t)total;
        if (!archive_add_member(&total, name_length, payloads[i].size, &names[i]))
            goto cleanup;
    }
    if (total > UINT32_MAX || total > SIZE_MAX || !(output = calloc(1, (size_t)total)))
        goto cleanup;
    memcpy(output, "!<arch>\n", 8);
    unsigned char *header = output + 8;
    init_archive_header(header);
    memcpy(header, "#1/16", 5);
    if (!archive_write_size(header, (size_t)index_size))
        goto cleanup;
    memcpy(header + 60, "__.SYMDEF", 9);
    unsigned char *table = header + 76;
    object_put_u32(table, (uint32_t)(count * 8));
    for (size_t i = 0; i < archive.entry_count; ++i) {
        const unsigned char *entry = archive.entries + i * 8;
        size_t member = archive_member_number(&archive, native_u32(entry + 4));
        if (member == SIZE_MAX)
            goto cleanup;
        object_put_u32(table + 4 + i * 8, native_u32(entry));
        object_put_u32(table + 8 + i * 8, (uint32_t)offsets[member]);
    }
    unsigned char *strings = table + 8 + (size_t)count * 8;
    object_put_u32(strings - 4, (uint32_t)string_size);
    memcpy(strings, archive.strings, archive.string_size);
    size_t string_offset = archive.string_size;
    for (size_t i = 0; i < witness_count; ++i) {
        size_t index = archive.entry_count + i, length = strlen(witnesses[i]);
        object_put_u32(table + 4 + index * 8, (uint32_t)string_offset);
        object_put_u32(table + 8 + index * 8, (uint32_t)offsets[owners[i]]);
        strings[string_offset++] = '_';
        memcpy(strings + string_offset, witnesses[i], length + 1);
        string_offset += length + 1;
    }
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        size_t name_size = names[i], member_size = name_size + payloads[i].size;
        unsigned char *destination = output + offsets[i];
        if (data)
            memcpy(destination, data + member->header, 60);
        else
            init_archive_header(destination);
        if (!archive_write_name_size(destination, name_size) || !archive_write_size(destination, member_size))
            goto cleanup;
        if (name_members) {
            char member_name[sizeof("meo_m_00000000.o")];
            int length = snprintf(member_name, sizeof(member_name), "meo_m_%08x.o", (unsigned)i);
            if (length != (int)sizeof(member_name) - 1)
                goto cleanup;
            memcpy(destination + 60, member_name, (size_t)length);
        } else {
            size_t old_name_size = member->offset - member->header - 60;
            const unsigned char *name = data + member->header + 60;
            const unsigned char *terminator = memchr(name, 0, old_name_size);
            size_t name_length = terminator ? (size_t)(terminator - name) : old_name_size;
            memcpy(destination + 60, name, name_length);
        }
        memcpy(destination + 60 + name_size,
               payloads[i].owned ? payloads[i].owned : data + member->offset, payloads[i].size);
        if (member_size & 1)
            destination[60 + member_size] = '\n';
    }
    *result = output;
    *result_size = (size_t)total;
    output = NULL;
    ok = 1;
cleanup:
    free(offsets);
    free(names);
    free(output);
    return ok;
}

int native_check_macho_expanded(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    MacArchive archive = {0};
    ThinIndex index = {0};
    int ok = 0;
    const unsigned cpu = 0x0100000cu;
    if (!parse_archive(data, size, &archive) || !archive.entry_count ||
        !inspect_named_archive(data, cpu, &archive))
        goto done;
    index.count = archive.entry_count;
    index.definitions = calloc(index.count, sizeof(*index.definitions));
    if (!index.definitions)
        goto done;
    for (size_t i = 0; i < index.count; ++i) {
        const unsigned char *entry = archive.entries + i * 8;
        index.definitions[i] = (ThinDefinition){(const char *)archive.strings + native_u32(entry),
                                                 native_u32(entry + 4), 0};
    }
    qsort(index.definitions, index.count, sizeof(*index.definitions), compare_definitions);
    for (size_t i = 0; i < archive.count; ++i) {
        const MacArchiveMember *member = &archive.members[i];
        index.header = member->header;
        if (!collect_object_references(data + member->offset, NULL, NULL, 0, &index))
            goto done;
    }
    for (size_t i = 0; i < index.count; ++i)
        if (!index.definitions[i].seen)
            goto done;
    ok = native_inspect_macho_archive(data, size, cpu, symbols);
done:
    free(index.definitions);
    free(archive.members);
    return ok;
}

int native_mark_macho_witness_archive(const unsigned char *data, size_t size, unsigned cpu,
                                      NativeSymbol *symbols, const char *const *witnesses,
                                      size_t witness_count, unsigned char **result, size_t *result_size) {
    return mark_witness_archive(data, size, cpu, symbols, witnesses, witness_count, 0, 0, result, result_size);
}

int native_mark_macho_local_witness_archive(const unsigned char *data, size_t size, unsigned cpu,
                                            NativeSymbol *symbols, const char *const *witnesses,
                                            size_t witness_count, unsigned char **result, size_t *result_size) {
    return mark_witness_archive(data, size, cpu, symbols, witnesses, witness_count, 1, 0, result, result_size);
}

int native_macho_name_archive_members(const unsigned char *data, size_t size, unsigned cpu,
                                      unsigned char **result, size_t *result_size) {
    if (cpu != 0x0100000cu && cpu != 0x01000007u) {
        if (result)
            *result = NULL;
        if (result_size)
            *result_size = 0;
        return 0;
    }
    return mark_witness_archive(data, size, cpu, NULL, NULL, 0, 1, 1, result, result_size);
}

int native_macho_named_archive_count(const unsigned char *data, size_t size, unsigned cpu,
                                     size_t *member_count) {
    MacArchive archive = {0};
    int ok = 0;
    if (!member_count)
        return 0;
    *member_count = 0;
    if (!data || (cpu != 0x0100000cu && cpu != 0x01000007u) ||
        !parse_archive(data, size, &archive))
        return 0;
    if (inspect_named_archive(data, cpu, &archive)) {
        *member_count = archive.count;
        ok = 1;
    }
    free(archive.members);
    return ok;
}

typedef struct {
    uint64_t address[2];
    unsigned section[2], seen[2];
} MacImageWitness;

static int verify_witness_image(const unsigned char *data, size_t size, unsigned cpu, int library,
                                NativeSymbol *symbols, const char *const *witnesses,
                                size_t witness_count, int local, int allow_unselected) {
    MacObjectSection sections[256] = {{0}};
    MacImageWitness *found = NULL;
    NativeSymbol **providers = NULL;
    const unsigned char *symtab = NULL;
    size_t position = 32, section_count = 0, n = 0;
    uint64_t link_offset = 0, link_size = 0;
    unsigned platform = 0, have_linkedit = 0;
    int ok = 0;
    if (!data || !witnesses || !witness_count ||
        (cpu != 0x0100000cu && cpu != 0x01000007u) || size < 32 ||
        native_u32(data) != 0xfeedfacfu || native_u32(data + 4) != cpu ||
        (native_u32(data + 8) & 0x00ffffffu) != (cpu == 0x01000007u ? 3u : 0u) ||
        native_u32(data + 12) != (library ? 6u : 2u) ||
        witness_count > SIZE_MAX / sizeof(*found) || witness_count > SIZE_MAX / sizeof(*providers))
        return 0;
    if (!(found = calloc(witness_count, sizeof(*found))) ||
        !(providers = malloc(witness_count * sizeof(*providers))))
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (n == witness_count || !witness_identifier(symbol->name) ||
            !witness_identifier(witnesses[n]) || !strcmp(symbol->name, witnesses[n]))
            goto cleanup;
        for (size_t i = 0; i < n; ++i)
            if (!strcmp(symbol->name, providers[i]->name) ||
                !strcmp(witnesses[n], witnesses[i]) ||
                !strcmp(symbol->name, witnesses[i]) || !strcmp(witnesses[n], providers[i]->name))
                goto cleanup;
        providers[n++] = symbol;
    }
    if (n != witness_count)
        goto cleanup;
    uint32_t commands = native_u32(data + 16), bytes = native_u32(data + 20);
    if (commands > bytes / 8 || !native_in_range(size, 32, bytes))
        goto cleanup;
    size_t end = 32 + (size_t)bytes;
    for (uint32_t i = 0; i < commands; ++i) {
        if (end - position < 8)
            goto cleanup;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            goto cleanup;
        if (kind == 0x19) {
            if (length < 72)
                goto cleanup;
            uint32_t count = native_u32(command + 64), protection = native_u32(command + 60);
            uint64_t address = native_u64(command + 24), extent = native_u64(command + 32);
            uint64_t offset = native_u64(command + 40), file_size = native_u64(command + 48);
            if (count > 255 - section_count || count != (length - 72) / 80 ||
                (length - 72) % 80 || extent > UINT64_MAX - address || file_size > extent ||
                !native_in_range(size, offset, file_size))
                goto cleanup;
            if (!memcmp(command + 8, "__LINKEDIT\0", 11)) {
                if (have_linkedit || (protection & 4) || offset < end)
                    goto cleanup;
                have_linkedit = 1;
                link_offset = offset;
                link_size = file_size;
            }
            for (uint32_t j = 0; j < count; ++j) {
                const unsigned char *section = command + 72 + (size_t)j * 80;
                uint64_t start = native_u64(section + 32), span = native_u64(section + 40);
                uint32_t section_offset = native_u32(section + 48), flags = native_u32(section + 64);
                int executable = (protection & 4) && (flags & 0x80000400u) && !(flags & 0xffu);
                if (start < address || start - address > extent || span > extent - (start - address) ||
                    (executable && (!native_in_range(size, section_offset, span) ||
                                    section_offset < offset ||
                                    section_offset - offset > file_size ||
                                    section_offset - offset != start - address ||
                                    span > file_size - (section_offset - offset))))
                    goto cleanup;
                sections[++section_count] = (MacObjectSection){start, span, executable};
            }
        } else if (kind == 2) {
            if (symtab || length != 24)
                goto cleanup;
            symtab = command;
        } else if (kind == 0x32) {
            if (length < 24 || native_u32(command + 8) != 1 || platform ||
                native_u32(command + 20) != (length - 24) / 8 || (length - 24) % 8)
                goto cleanup;
            platform = 1;
        } else if (kind == 0x24) {
            if (length != 16 || platform)
                goto cleanup;
            platform = 1;
        } else if (kind == 0x25 || kind == 0x2f || kind == 0x30) {
            goto cleanup;
        }
        position += length;
    }
    if (position != end || !platform || !symtab || !have_linkedit)
        goto cleanup;
    uint32_t symoff = native_u32(symtab + 8), nsyms = native_u32(symtab + 12);
    uint32_t stroff = native_u32(symtab + 16), strsize = native_u32(symtab + 20);
    uint64_t symbol_bytes = (uint64_t)nsyms * 16;
    if (symoff < link_offset || stroff < link_offset ||
        !native_in_range((size_t)link_size, symoff - link_offset, symbol_bytes) ||
        !native_in_range((size_t)link_size, stroff - link_offset, strsize) ||
        (symbol_bytes && strsize && symoff < (uint64_t)stroff + strsize &&
         stroff < (uint64_t)symoff + symbol_bytes))
        goto cleanup;
    for (uint32_t i = 0; i < nsyms; ++i) {
        const unsigned char *entry = data + symoff + (size_t)i * 16;
        uint32_t name_offset = native_u32(entry);
        if (name_offset >= strsize || !memchr(data + stroff + name_offset, 0, strsize - name_offset))
            goto cleanup;
        const char *name = (const char *)data + stroff + name_offset;
        if (*name != '_')
            continue;
        for (size_t j = 0; j < witness_count; ++j) {
            int which = !strcmp(name + 1, providers[j]->name) ? 0 :
                        !strcmp(name + 1, witnesses[j]) ? 1 : -1;
            if (which < 0)
                continue;
            unsigned type = entry[4], section = entry[5];
            uint64_t address = native_u64(entry + 8);
            if ((type & 0xeeu) != 0x0eu || (local && which == 1 && type != 0x0eu) ||
                (native_u16(entry + 6) & 0x80u) ||
                !section || section > section_count || !sections[section].executable ||
                address < sections[section].address ||
                address - sections[section].address >= sections[section].size || found[j].seen[which]++)
                goto cleanup;
            found[j].section[which] = section;
            found[j].address[which] = address;
        }
    }
    for (size_t i = 0; i < witness_count; ++i) {
        if (allow_unselected && !providers[i]->called && !found[i].seen[0] && !found[i].seen[1])
            continue;
        if (!found[i].seen[0] || !found[i].seen[1] ||
            found[i].section[0] != found[i].section[1] ||
            found[i].address[0] != found[i].address[1])
            goto cleanup;
    }
    ok = 1;
cleanup:
    free(providers);
    free(found);
    return ok;
}

int native_verify_macho_witness_image(const unsigned char *data, size_t size, unsigned cpu, int library,
                                      NativeSymbol *symbols, const char *const *witnesses,
                                      size_t witness_count) {
    return verify_witness_image(data, size, cpu, library, symbols, witnesses, witness_count, 0, 0);
}

int native_verify_macho_local_witness_image(const unsigned char *data, size_t size, unsigned cpu, int library,
                                            NativeSymbol *symbols, const char *const *witnesses,
                                            size_t witness_count) {
    return verify_witness_image(data, size, cpu, library, symbols, witnesses, witness_count, 1, 0);
}

int native_verify_macho_selected_witnesses(const unsigned char *data, size_t size, unsigned cpu,
                                           int library, NativeSymbol *symbols,
                                           const char *const *witnesses, size_t witness_count) {
    return verify_witness_image(data, size, cpu, library, symbols, witnesses, witness_count, 1, 1);
}
