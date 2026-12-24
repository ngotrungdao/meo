#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_archive.h"

typedef struct ArchiveMember {
    size_t header, offset, size, long_name;
} ArchiveMember;

typedef struct ArchiveWitness {
    const char *prefix;
    const size_t *indices;
    size_t global_count;
    NativeArchiveWitnessMarker mark;
    NativeArchiveWitnessNames names_available;
    unsigned char **result;
    size_t *result_size;
} ArchiveWitness;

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

static size_t member_index(const ArchiveMember *members, size_t count, uint32_t offset) {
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

static void put_big32(unsigned char *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(value >> (24 - i * 8));
}

static int archive_header(unsigned char *header, const char *name, size_t size) {
    char length[32];
    int written = snprintf(length, sizeof(length), "%zu", size);
    if (strlen(name) > 16 || written < 1 || written > 10)
        return 0;
    memset(header, ' ', 60);
    memcpy(header, name, strlen(name));
    header[16] = header[28] = header[34] = header[40] = '0';
    memcpy(header + 48, length, (size_t)written);
    header[58] = '`';
    header[59] = '\n';
    return 1;
}

static int rewrite_coff_archive(const unsigned char *data, const ArchiveMember *members, size_t member_count,
                                const NativeArchiveIndex *index, size_t index_count,
                                const unsigned char *table, size_t table_size, NativeSymbol *symbols,
                                NativeArchiveMemberInspector inspect_member, ArchiveWitness *witness) {
    unsigned char **marked = NULL, *output = NULL;
    size_t *sizes = NULL, *providers = NULL, *indices = NULL, *offsets = NULL;
    NativeSymbol *subset = NULL;
    size_t symbol_count = 0;
    int ok = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (symbol->local_definitions != 1 || symbol_count == UINT32_MAX)
            return 0;
        ++symbol_count;
    }
    if (!witness->global_count || index_count > UINT32_MAX - symbol_count ||
        member_count > SIZE_MAX / sizeof(*marked) || symbol_count > SIZE_MAX / sizeof(*providers) ||
        symbol_count > SIZE_MAX / sizeof(*subset))
        return 0;
    marked = calloc(member_count ? member_count : 1, sizeof(*marked));
    sizes = calloc(member_count ? member_count : 1, sizeof(*sizes));
    offsets = calloc(member_count ? member_count : 1, sizeof(*offsets));
    providers = calloc(symbol_count ? symbol_count : 1, sizeof(*providers));
    indices = calloc(symbol_count ? symbol_count : 1, sizeof(*indices));
    subset = calloc(symbol_count ? symbol_count : 1, sizeof(*subset));
    if (!marked || !sizes || !offsets || !providers || !indices || !subset)
        goto cleanup;
    for (size_t i = 0; i < symbol_count; ++i)
        providers[i] = SIZE_MAX;
    for (size_t i = 0; i < member_count; ++i) {
        const unsigned char *member = data + members[i].offset;
        size_t subset_count = 0, symbol_index = 0;
        if (!witness->names_available(member, members[i].size, witness->prefix, witness->global_count))
            goto cleanup;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++symbol_index) {
            NativeSymbol probe = {0};
            probe.name = symbol->name;
            if (!inspect_member(member, members[i].size, members[i].header, index, index_count, &probe))
                goto cleanup;
            if (!probe.local_definitions)
                continue;
            if (probe.local_definitions != 1 || providers[symbol_index] != SIZE_MAX)
                goto cleanup;
            providers[symbol_index] = i;
            subset[subset_count] = (NativeSymbol){0};
            subset[subset_count].name = symbol->name;
            if (subset_count)
                subset[subset_count - 1].next = &subset[subset_count];
            indices[subset_count++] = witness->indices ? witness->indices[symbol_index] : symbol_index;
        }
        sizes[i] = members[i].size;
        if (subset_count && !witness->mark(member, members[i].size, subset, witness->prefix,
                                           indices, &marked[i], &sizes[i]))
            goto cleanup;
    }
    size_t names = 0, cursor = 4 + index_count * 4;
    for (size_t i = 0; i < index_count; ++i) {
        const unsigned char *end = memchr(table + cursor, 0, table_size - cursor);
        if (!end || names > SIZE_MAX - (size_t)(end - (table + cursor)) - 1)
            goto cleanup;
        names += (size_t)(end - (table + cursor)) + 1;
        cursor = (size_t)(end - table) + 1;
    }
    for (size_t i = 0; i < witness->global_count; ++i) {
        char alias[128];
        int length = snprintf(alias, sizeof(alias), "%s%zu", witness->prefix, i);
        if (length < 0 || (size_t)length >= sizeof(alias))
            goto cleanup;
        for (size_t j = 0; j < index_count; ++j)
            if (!strcmp(index[j].name, alias))
                goto cleanup;
    }
    for (size_t i = 0; i < symbol_count; ++i) {
        char alias[128];
        size_t ordinal = witness->indices ? witness->indices[i] : i;
        int length = snprintf(alias, sizeof(alias), "%s%zu", witness->prefix, ordinal);
        if (providers[i] == SIZE_MAX || length < 0 || (size_t)length >= sizeof(alias) ||
            names > SIZE_MAX - (size_t)length - 1)
            goto cleanup;
        names += (size_t)length + 1;
    }
    if (index_count + symbol_count > (SIZE_MAX - 4) / 4 ||
        names > SIZE_MAX - 4 - (index_count + symbol_count) * 4)
        goto cleanup;
    size_t new_table_size = 4 + (index_count + symbol_count) * 4 + names;
    if (new_table_size > SIZE_MAX - 69)
        goto cleanup;
    size_t total = 68 + new_table_size + (new_table_size & 1);
    for (size_t i = 0; i < member_count; ++i) {
        if (total > UINT32_MAX || total > SIZE_MAX - 61 || sizes[i] > SIZE_MAX - total - 61)
            goto cleanup;
        offsets[i] = total;
        total += 60 + sizes[i] + (sizes[i] & 1);
    }
    if (total > UINT32_MAX || !(output = calloc(1, total)))
        goto cleanup;
    memcpy(output, "!<arch>\n", 8);
    if (!archive_header(output + 8, "/", new_table_size))
        goto cleanup;
    unsigned char *new_table = output + 68;
    put_big32(new_table, (uint32_t)(index_count + symbol_count));
    for (size_t i = 0; i < index_count; ++i) {
        size_t member = member_index(members, member_count, big32(table + 4 + i * 4));
        if (member == SIZE_MAX)
            goto cleanup;
        put_big32(new_table + 4 + i * 4, (uint32_t)offsets[member]);
    }
    for (size_t i = 0; i < symbol_count; ++i)
        put_big32(new_table + 4 + (index_count + i) * 4, (uint32_t)offsets[providers[i]]);
    size_t name_pos = 4 + (index_count + symbol_count) * 4;
    size_t old_names = 4 + index_count * 4;
    size_t old_name_bytes = cursor - old_names;
    memcpy(new_table + name_pos, table + old_names, old_name_bytes);
    name_pos += old_name_bytes;
    for (size_t i = 0; i < symbol_count; ++i) {
        int length = snprintf((char *)new_table + name_pos, new_table_size - name_pos,
                              "%s%zu", witness->prefix, witness->indices ? witness->indices[i] : i);
        if (length < 0 || (size_t)length >= new_table_size - name_pos)
            goto cleanup;
        name_pos += (size_t)length + 1;
    }
    if (new_table_size & 1)
        output[68 + new_table_size] = '\n';
    for (size_t i = 0; i < member_count; ++i) {
        char name[17];
        int length = snprintf(name, sizeof(name), "m%zu.o/", i);
        if (length < 0 || (size_t)length >= sizeof(name) ||
            !archive_header(output + offsets[i], name, sizes[i]))
            goto cleanup;
        memcpy(output + offsets[i] + 60, marked[i] ? marked[i] : data + members[i].offset, sizes[i]);
        if (sizes[i] & 1)
            output[offsets[i] + 60 + sizes[i]] = '\n';
    }
    *witness->result = output;
    *witness->result_size = total;
    output = NULL;
    ok = 1;
cleanup:
    if (marked)
        for (size_t i = 0; i < member_count; ++i)
            free(marked[i]);
    free(marked);
    free(sizes);
    free(offsets);
    free(providers);
    free(indices);
    free(subset);
    free(output);
    return ok;
}

static int inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           NativeArchiveMemberInspector inspect_member, int coff, ArchiveWitness *witness) {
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
    if (witness && !rewrite_coff_archive(data, members, member_count, index, index_count,
                                         table, index_size, symbols, inspect_member, witness))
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
    return inspect_archive(data, size, symbols, inspect_member, 0, NULL);
}

int native_inspect_coff_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                NativeArchiveMemberInspector inspect_member) {
    return inspect_archive(data, size, symbols, inspect_member, 1, NULL);
}

int native_mark_coff_witness_archive(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                     const char *prefix, const size_t *indices, size_t global_count,
                                     NativeArchiveMemberInspector inspect_member,
                                     NativeArchiveWitnessMarker mark_member,
                                     NativeArchiveWitnessNames names_available,
                                     unsigned char **result, size_t *result_size) {
    if (!result || !result_size)
        return 0;
    *result = NULL;
    *result_size = 0;
    if (!prefix || !global_count || !inspect_member || !mark_member || !names_available)
        return 0;
    size_t count = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->name || count == SIZE_MAX / sizeof(NativeSymbol) ||
            (indices ? indices[count] >= global_count : count >= global_count))
            return 0;
        if (indices)
            for (size_t i = 0; i < count; ++i)
                if (indices[i] == indices[count])
                    return 0;
        for (NativeSymbol *other = symbols; other != symbol; other = other->next)
            if (!strcmp(other->name, symbol->name))
                return 0;
        ++count;
    }
    NativeSymbol *copy = calloc(count ? count : 1, sizeof(*copy));
    if (!copy)
        return 0;
    size_t i = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++i) {
        copy[i].name = symbol->name;
        copy[i].next = i + 1 < count ? &copy[i + 1] : NULL;
    }
    ArchiveWitness witness = {prefix, indices, global_count, mark_member, names_available, result, result_size};
    int ok = inspect_archive(data, size, count ? copy : NULL, inspect_member, 1, &witness);
    free(copy);
    return ok;
}

