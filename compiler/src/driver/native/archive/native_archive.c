#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_archive.h"
#include "../elf-x64/native_elf_object.h"

int native_matches_symbol(NativeSymbol *symbols, const char *name) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!strcmp(symbol->name, name))
            return 1;
    return 0;
}

int native_record_definition(NativeSymbol *symbols, const char *name, int function) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (strcmp(symbol->name, name))
            continue;
        if (!function) {
            fprintf(stderr, "native symbol '%s' is not a function definition\n", name);
            return 0;
        }
        if (++symbol->local_definitions > 1) {
            fprintf(stderr, "native library has multiple definitions of '%s'\n", name);
            return 0;
        }
    }
    return 1;
}

typedef struct ArchiveMember {
    size_t header, offset, size, long_name;
} ArchiveMember;

static uint32_t big32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int archive_size(const unsigned char *field, uint64_t *result) {
    uint64_t value = 0;
    int digits = 0, spaces = 0;
    for (unsigned i = 0; i < 10; i++) {
        unsigned char c = field[i];
        if (c == ' ') {
            spaces = digits;
        } else if (c >= '0' && c <= '9' && !spaces) {
            if (value > (UINT64_MAX - (c - '0')) / 10)
                return 0;
            value = value * 10 + c - '0';
            digits = 1;
        } else {
            return 0;
        }
    }
    *result = value;
    return digits;
}

int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    ArchiveMember *members = NULL;
    NativeArchiveIndex *index = NULL;
    size_t member_count = 0, member_capacity = 0, index_count = 0, index_offset = 0, index_size = 0;
    size_t names_offset = 0, names_size = 0;
    int ok = 0;
    if (size < 8 || memcmp(data, "!<arch>\n", 8))
        return 0;
    for (size_t pos = 8; pos < size;) {
        if (!native_in_range(size, pos, 60) || data[pos + 58] != '`' || data[pos + 59] != '\n')
            goto cleanup;
        uint64_t member_size;
        if (!archive_size(data + pos + 48, &member_size) ||
            !native_in_range(size, (uint64_t)pos + 60, member_size + (member_size & 1)))
            goto cleanup;
        size_t offset = pos + 60, bytes = (size_t)member_size;
        char name[17];
        memcpy(name, data + pos, 16);
        name[16] = 0;
        for (int i = 15; i >= 0 && name[i] == ' '; i--)
            name[i] = 0;
        if (!strcmp(name, "/")) {
            if (index_offset)
                goto cleanup;
            index_offset = offset;
            index_size = bytes;
        } else if (!strcmp(name, "//")) {
            if (names_offset)
                goto cleanup;
            names_offset = offset;
            names_size = bytes;
        } else if (!strcmp(name, "/SYM64/") || !strncmp(name, "__.SYMDEF", 9)) {
            goto cleanup;
        } else {
            size_t long_name = SIZE_MAX;
            if (name[0] == '/') {
                char *end;
                unsigned long number = strtoul(name + 1, &end, 10);
                if (!name[1] || *end)
                    goto cleanup;
                long_name = number;
            }
            if (!strncmp(name, "#1/", 3)) {
                char *end;
                unsigned long extra = strtoul(name + 3, &end, 10);
                if (!name[3] || *end || extra > bytes)
                    goto cleanup;
                offset += extra;
                bytes -= extra;
            }
            if (member_count == member_capacity) {
                if (member_capacity > SIZE_MAX / sizeof(*members) / 2)
                    goto cleanup;
                member_capacity = member_capacity ? member_capacity * 2 : 16;
                ArchiveMember *grown = realloc(members, member_capacity * sizeof(*members));
                if (!grown)
                    goto cleanup;
                members = grown;
            }
            members[member_count++] = (ArchiveMember){pos, offset, bytes, long_name};
        }
        pos = offset + bytes + (size_t)(member_size & 1);
    }
    if (!index_offset || index_size < 4)
        goto cleanup;
    for (size_t i = 0; i < member_count; i++)
        if (members[i].long_name != SIZE_MAX) {
            size_t at = members[i].long_name;
            if (!names_offset || at >= names_size ||
                (at && data[names_offset + at - 1] != '\n'))
                goto cleanup;
            const unsigned char *end = memchr(data + names_offset + at, '\n', names_size - at);
            if (!end || end == data + names_offset + at || end[-1] != '/')
                goto cleanup;
        }
    const unsigned char *table = data + index_offset;
    uint32_t entries = big32(table);
    if ((uint64_t)entries * 4 + 4 > index_size)
        goto cleanup;
    if (entries) {
        index = calloc(entries, sizeof(*index));
        if (!index)
            goto cleanup;
    }
    size_t cursor = 4 + (size_t)entries * 4;
    for (uint32_t i = 0; i < entries; i++) {
        uint32_t offset = big32(table + 4 + (size_t)i * 4);
        size_t low = 0, high = member_count;
        while (low < high) {
            size_t middle = low + (high - low) / 2;
            if (members[middle].header < offset)
                low = middle + 1;
            else
                high = middle;
        }
        if (low == member_count || members[low].header != offset || cursor >= index_size)
            goto cleanup;
        const unsigned char *end = memchr(table + cursor, 0, index_size - cursor);
        if (!end)
            goto cleanup;
        index[index_count++] = (NativeArchiveIndex){(const char *)(table + cursor), offset};
        cursor = (size_t)(end - table) + 1;
    }
    for (size_t i = 0; i < member_count; i++)
        if (!native_inspect_elf_object(data + members[i].offset, members[i].size, members[i].header,
                         index, index_count, symbols, 0))
            goto cleanup;
    ok = 1;
cleanup:
    free(index);
    free(members);
    return ok;
}

