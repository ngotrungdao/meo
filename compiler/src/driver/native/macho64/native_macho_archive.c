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
