#include "native_macho_archive.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t header, offset, size;
} MacArchiveMember;

typedef struct {
    uint64_t address, size;
    int executable;
} MacObjectSection;

static int decimal_field(const unsigned char *field, size_t width, size_t *value) {
    size_t result = 0;
    int digits = 0, trailing = 0;
    for (size_t i = 0; i < width; ++i) {
        unsigned char c = field[i];
        if (c == ' ') {
            if (digits)
                trailing = 1;
        } else if (c >= '0' && c <= '9' && !trailing) {
            if (result > (SIZE_MAX - (c - '0')) / 10)
                return 0;
            result = result * 10 + c - '0';
            digits = 1;
        } else {
            return 0;
        }
    }
    *value = result;
    return digits;
}

static int member_exists(const MacArchiveMember *members, size_t count, uint32_t offset) {
    size_t low = 0, high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (members[middle].header < offset)
            low = middle + 1;
        else
            high = middle;
    }
    return low < count && members[low].header == offset;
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
                          NativeSymbol *symbols) {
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
            if (length < 24 || native_u32(command + 8) != 1 || platform ||
                native_u32(command + 20) != (length - 24) / 8)
                return 0;
            platform = 1;
        } else if (kind == 0x24) {
            if (length != 16 || platform)
                return 0;
            platform = 1;
        } else if (kind == 0x25 || kind == 0x2f || kind == 0x30) {
            return 0;
        }
        position += length;
    }
    if (position != end || !symtab || !platform)
        return 0;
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

int native_inspect_macho_archive(const unsigned char *data, size_t size, unsigned cpu,
                                 NativeSymbol *symbols) {
    MacArchiveMember *members = NULL;
    size_t count = 0, capacity = 0, index_offset = 0, index_size = 0;
    int ok = 0;
    if (size < 8 || memcmp(data, "!<arch>\n", 8))
        return 0;
    for (size_t pos = 8; pos < size;) {
        size_t bytes, name_bytes;
        if (!native_in_range(size, pos, 60) || data[pos + 58] != '`' || data[pos + 59] != '\n' ||
            !decimal_field(data + pos + 48, 10, &bytes) ||
            !native_in_range(size, (uint64_t)pos + 60, (uint64_t)bytes + (bytes & 1)) ||
            memcmp(data + pos, "#1/", 3) || !decimal_field(data + pos + 3, 13, &name_bytes) ||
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
            members[count++] = (MacArchiveMember){pos, offset + name_bytes, bytes - name_bytes};
        }
        pos = offset + bytes + (bytes & 1);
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
        if (offset >= string_bytes || (offset && strings[offset - 1]) ||
            !memchr(strings + offset, 0, string_bytes - offset) || !strings[offset] ||
            !member_exists(members, count, native_u32(entry + 4)))
            goto cleanup;
    }
    for (size_t i = 0; i < count; ++i)
        if (!inspect_archive_object(data + members[i].offset, members[i].size, cpu, members[i].header,
                            entries, entry_count, strings, symbols))
            goto cleanup;
    ok = 1;
cleanup:
    free(members);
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

int native_mark_macho_witness_object(const unsigned char *data, size_t size, unsigned cpu,
                                     const char *provider, const char *witness,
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
                                (const unsigned char *)provider_name, &symbol) ||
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
            if ((info & 0x08000000u) && index >= undefined)
                object_put_u32(entry, (info & 0xff000000u) | (index + 1));
        }
    }
    unsigned char *new_symbols = output + aligned;
    memcpy(new_symbols, data + symoff, (size_t)undefined * 16);
    unsigned char *alias = new_symbols + (size_t)undefined * 16;
    memcpy(alias, data + symoff + target * 16, 16);
    object_put_u32(alias, strsize);
    alias[7] |= 0x02;
    memcpy(alias + 16, data + symoff + (size_t)undefined * 16, (size_t)nundefined * 16);
    size_t new_strings = aligned + ((size_t)nsyms + 1) * 16;
    memcpy(output + new_strings, data + stroff, strsize);
    output[new_strings + strsize] = '_';
    memcpy(output + new_strings + strsize + 1, witness, witness_length + 1);
    object_put_u32(output + symtab + 8, (uint32_t)aligned);
    object_put_u32(output + symtab + 12, nsyms + 1);
    object_put_u32(output + symtab + 16, (uint32_t)new_strings);
    object_put_u32(output + symtab + 20, strsize + (uint32_t)witness_length + 2);
    object_put_u32(output + dysymtab + 20, definitions + 1);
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
