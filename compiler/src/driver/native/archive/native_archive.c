#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_archive.h"

typedef struct ArchiveMember {
    size_t header, offset, size, long_name;
} ArchiveMember;

static uint32_t big32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int compare_index_entries(const void *left, const void *right) {
    const NativeArchiveIndex *a = left, *b = right;
    int comparison = strcmp(a->name, b->name);
    if (comparison)
        return comparison;
    return (a->member > b->member) - (a->member < b->member);
}

static int has_member(const ArchiveMember *members, size_t count, uint32_t offset) {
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

static int inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           NativeArchiveMemberInspector inspect_member, int coff) {
    ArchiveMember *members = NULL;
    NativeArchiveIndex *index = NULL, *second_index = NULL;
    size_t member_count = 0, member_capacity = 0, index_count = 0, index_offset = 0, index_size = 0;
    size_t second_offset = 0, second_size = 0;
    size_t names_offset = 0, names_size = 0, next_special = 0;
    int ok = 0;
    if (!inspect_member || size < 8 || memcmp(data, "!<arch>\n", 8))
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
        if (coff && !index_offset && (pos != 8 || strcmp(name, "/")))
            goto cleanup;
        if (!strcmp(name, "/")) {
            if (!index_offset) {
                index_offset = offset;
                index_size = bytes;
            } else if (coff && !second_offset && pos == next_special) {
                second_offset = offset;
                second_size = bytes;
            } else {
                goto cleanup;
            }
            next_special = offset + bytes + (size_t)(member_size & 1);
        } else if (!strcmp(name, "//")) {
            if (names_offset || (coff && pos != next_special))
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
                (at && data[names_offset + at - 1] != (second_offset ? 0 : '\n')))
                goto cleanup;
            if (second_offset) {
                const unsigned char *end = memchr(data + names_offset + at, 0, names_size - at);
                if (!end || end == data + names_offset + at)
                    goto cleanup;
            } else {
                const unsigned char *end = memchr(data + names_offset + at, '\n', names_size - at);
                if (!end || end == data + names_offset + at || end[-1] != '/')
                    goto cleanup;
            }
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
        if (!has_member(members, member_count, offset) || cursor >= index_size)
            goto cleanup;
        const unsigned char *end = memchr(table + cursor, 0, index_size - cursor);
        if (!end)
            goto cleanup;
        index[index_count++] = (NativeArchiveIndex){(const char *)(table + cursor), offset};
        cursor = (size_t)(end - table) + 1;
    }
    if (second_offset) {
        const unsigned char *second = data + second_offset;
        if (second_size < 8)
            goto cleanup;
        uint32_t count = native_u32(second);
        uint64_t symbol_count_offset = 4 + (uint64_t)count * 4;
        if (!native_in_range(second_size, symbol_count_offset, 4))
            goto cleanup;
        uint32_t second_count = native_u32(second + (size_t)symbol_count_offset);
        uint64_t indices_offset = symbol_count_offset + 4;
        if (second_count != index_count ||
            !native_in_range(second_size, indices_offset, (uint64_t)second_count * 2))
            goto cleanup;
        if (second_count) {
            second_index = calloc(second_count, sizeof(*second_index));
            if (!second_index)
                goto cleanup;
        }
        cursor = (size_t)(indices_offset + (uint64_t)second_count * 2);
        for (uint32_t i = 0; i < second_count; ++i) {
            unsigned member = native_u16(second + (size_t)indices_offset + (size_t)i * 2);
            if (!member || member > count || cursor >= second_size)
                goto cleanup;
            uint32_t offset = native_u32(second + 4 + (size_t)(member - 1) * 4);
            const unsigned char *end = memchr(second + cursor, 0, second_size - cursor);
            if (!end || !has_member(members, member_count, offset))
                goto cleanup;
            second_index[i] = (NativeArchiveIndex){(const char *)(second + cursor), offset};
            cursor = (size_t)(end - second) + 1;
        }
        if (index_count) {
            qsort(index, index_count, sizeof(*index), compare_index_entries);
            qsort(second_index, index_count, sizeof(*second_index), compare_index_entries);
            for (size_t i = 0; i < index_count; ++i)
                if (compare_index_entries(&index[i], &second_index[i]))
                    goto cleanup;
        }
    }
    for (size_t i = 0; i < member_count; i++)
        if (!inspect_member(data + members[i].offset, members[i].size, members[i].header,
                            index, index_count, symbols))
            goto cleanup;
    ok = 1;
cleanup:
    free(index);
    free(second_index);
    free(members);
    return ok;
}

int native_inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           NativeArchiveMemberInspector inspect_member) {
    return inspect_archive(data, size, symbols, inspect_member, 0);
}

int native_inspect_coff_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                NativeArchiveMemberInspector inspect_member) {
    return inspect_archive(data, size, symbols, inspect_member, 1);
}

