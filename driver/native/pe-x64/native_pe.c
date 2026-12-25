#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_pe.h"

typedef struct {
    const unsigned char *data, *strings;
    size_t size;
    uint32_t offset, count, string_size;
    unsigned sections;
} CoffObject;

typedef struct {
    char short_name[9];
    const char *name;
    uint32_t value;
    int section;
    unsigned type, storage, auxiliary;
} CoffSymbol;

static void put32(unsigned char *p, uint32_t value);

static int coff_open(CoffObject *object, const unsigned char *data, size_t size) {
    if (size < 20 || native_u16(data) != 0x8664 || !native_u16(data + 2) ||
        native_u16(data + 16) != 0)
        return 0;
    unsigned sections = native_u16(data + 2);
    uint32_t offset = native_u32(data + 8), count = native_u32(data + 12);
    uint64_t table_end = (uint64_t)offset + (uint64_t)count * 18;
    if (!count || offset < 20 + (uint64_t)sections * 40 ||
        !native_in_range(size, 20, (uint64_t)sections * 40) ||
        !native_in_range(size, offset, (uint64_t)count * 18) ||
        !native_in_range(size, table_end, 4))
        return 0;
    uint32_t string_size = native_u32(data + (size_t)table_end);
    if (string_size < 4 || !native_in_range(size, table_end, string_size))
        return 0;
    for (unsigned i = 0; i < sections; i++) {
        const unsigned char *section = data + 20 + (size_t)i * 40;
        uint32_t raw = native_u32(section + 20), bytes = native_u32(section + 16);
        unsigned flags = native_u32(section + 36);
        if (!raw && (flags & 0x80))
            continue;
        if (!native_in_range(size, raw, bytes) ||
            (bytes && ((uint64_t)raw < 20 + (uint64_t)sections * 40 ||
                       ((uint64_t)raw < table_end + string_size && (uint64_t)raw + bytes > offset))))
            return 0;
    }
    *object = (CoffObject){data, data + (size_t)table_end, size, offset, count, string_size, sections};
    return 1;
}

static int coff_symbol(const CoffObject *object, uint32_t position, CoffSymbol *symbol) {
    const unsigned char *entry = object->data + object->offset + (size_t)position * 18;
    symbol->auxiliary = entry[17];
    if (symbol->auxiliary > object->count - position - 1)
        return 0;
    if (!native_u32(entry)) {
        uint32_t offset = native_u32(entry + 4);
        if (offset < 4 || offset >= object->string_size)
            return 0;
        symbol->name = (const char *)object->strings + offset;
        if (!memchr(symbol->name, 0, object->string_size - offset))
            return 0;
    } else {
        memcpy(symbol->short_name, entry, 8);
        symbol->short_name[8] = 0;
        symbol->name = symbol->short_name;
    }
    symbol->value = native_u32(entry + 8);
    symbol->section = (int16_t)native_u16(entry + 12);
    symbol->type = native_u16(entry + 14);
    symbol->storage = entry[16];
    return symbol->section >= -2 &&
           (symbol->section <= 0 || (unsigned)symbol->section <= object->sections);
}

static int coff_export_directives_safe(const unsigned char *data, size_t size, NativeSymbol *exports) {
    size_t pos = 0;
    while (pos < size) {
        while (pos < size && data[pos] == ' ')
            ++pos;
        if (pos == size)
            break;
        static const char option[] = "-export:";
        if (size - pos < sizeof(option) - 1 || memcmp(data + pos, option, sizeof(option) - 1))
            return 0;
        pos += sizeof(option) - 1;
        size_t start = pos;
        while (pos < size && ((data[pos] >= 'a' && data[pos] <= 'z') ||
                              (data[pos] >= 'A' && data[pos] <= 'Z') ||
                              (data[pos] >= '0' && data[pos] <= '9') || data[pos] == '_'))
            ++pos;
        if (pos == start || (pos < size && data[pos] != ' '))
            return 0;
        int found = 0;
        for (NativeSymbol *symbol = exports; symbol; symbol = symbol->next)
            if (strlen(symbol->name) == pos - start && !memcmp(data + start, symbol->name, pos - start)) {
                found = 1;
                break;
            }
        if (!found)
            return 0;
    }
    return 1;
}

static int coff_sections_safe(const CoffObject *object, NativeSymbol *exports) {
    for (unsigned i = 0; i < object->sections; ++i) {
        const unsigned char *section = object->data + 20 + (size_t)i * 40;
        char short_name[9];
        memcpy(short_name, section, 8);
        short_name[8] = 0;
        const char *name = short_name;
        if (short_name[0] == '/') {
            uint32_t offset = 0;
            unsigned j = 1;
            if (short_name[j] < '0' || short_name[j] > '9')
                return 0;
            for (; j < 8 && short_name[j] >= '0' && short_name[j] <= '9'; ++j)
                offset = offset * 10 + (unsigned)(short_name[j] - '0');
            for (; j < 8; ++j)
                if (short_name[j] && short_name[j] != ' ')
                    return 0;
            if (offset < 4 || offset >= object->string_size)
                return 0;
            name = (const char *)object->strings + offset;
            if (!memchr(name, 0, object->string_size - offset))
                return 0;
        }
        if (!strcmp(name, ".drectve")) {
            uint32_t bytes = native_u32(section + 16), raw = native_u32(section + 20);
            if (!exports || (bytes && !raw) ||
                !coff_export_directives_safe(object->data + raw, bytes, exports)) {
                fputs("native COFF object contains unsupported linker directives\n", stderr);
                return 0;
            }
        }
    }
    return 1;
}

static int coff_function_definition(const CoffObject *object, const CoffSymbol *symbol) {
    if (symbol->storage != 2 || symbol->section <= 0)
        return 0;
    const unsigned char *section = object->data + 20 + (size_t)(symbol->section - 1) * 40;
    unsigned flags = native_u32(section + 36);
    return native_u32(section + 20) && (symbol->type & 0x30) == 0x20 && (flags & 0x20) &&
           (flags & 0x20000000u) && symbol->value < native_u32(section + 16);
}

static int coff_primary_function(const CoffObject *object, uint32_t position) {
    for (uint32_t i = 0; i < object->count;) {
        CoffSymbol entry;
        if (!coff_symbol(object, i, &entry))
            return 0;
        if (i == position)
            return coff_function_definition(object, &entry);
        i += 1 + entry.auxiliary;
    }
    return 0;
}

int native_inspect_coff_header(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    CoffObject object;
    if (!coff_open(&object, data, size))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        int found = 0, defined = 0;
        for (uint32_t i = 0; i < object.count;) {
            CoffSymbol entry;
            if (!coff_symbol(&object, i, &entry))
                return 0;
            if (!strcmp(symbol->name, entry.name)) {
                if (entry.section != 0 || entry.value != 0)
                    defined = 1;
                else if (entry.storage == 2 && !entry.auxiliary)
                    found = 1;
            }
            i += 1 + entry.auxiliary;
        }
        if (!found || defined) {
            fprintf(stderr, "C header must declare '%s' as an external function, not define it inline or locally\n",
                    symbol->name);
            return 0;
        }
    }
    return 1;
}

/* Match undefined externals against the GNU import archive's first linker
   member. Return -1 for an unavailable or unfamiliar index. The final link
   still performs all symbol and provider checks. */
int native_coff_imports(const unsigned char *data, size_t size,
                        const unsigned char *archive, size_t length) {
    CoffObject object;
    if (!coff_open(&object, data, size) || length < 72 ||
        memcmp(archive, "!<arch>\n/ ", 10) || memcmp(archive + 66, "`\n", 2))
        return -1;
    size_t bytes = 0;
    for (unsigned i = 56; i < 66 && archive[i] != ' '; ++i) {
        if (archive[i] < '0' || archive[i] > '9') return -1;
        bytes = bytes * 10 + archive[i] - '0';
    }
    const unsigned char *index = archive + 68;
    size_t count = ((size_t)index[0] << 24) | ((size_t)index[1] << 16) |
                   ((size_t)index[2] << 8) | index[3];
    if (bytes < 4 || bytes > length - 68 || !count || count > (bytes - 4) / 4) return -1;
    const char *first = (const char *)index + 4 + 4 * count;
    const char *end = (const char *)index + bytes;
    for (uint32_t i = 0; i < object.count;) {
        CoffSymbol entry;
        if (!coff_symbol(&object, i, &entry)) return -1;
        i += 1 + entry.auxiliary;
        if (entry.section || entry.value || entry.storage != 2) continue;
        const char *name = first;
        for (size_t j = 0; j < count; ++j) {
            const char *next = memchr(name, 0, (size_t)(end - name));
            if (!next) return -1;
            if (!strcmp(entry.name, name)) return 1;
            name = next + 1;
        }
    }
    return 0;
}

int native_inspect_coff_generated_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                         NativeSymbol *exports) {
    CoffObject object;
    if (!coff_open(&object, data, size) || !coff_sections_safe(&object, exports))
        return 0;
    for (uint32_t i = 0; i < object.count;) {
        CoffSymbol entry;
        if (!coff_symbol(&object, i, &entry))
            return 0;
        i += 1 + entry.auxiliary;
        const char *name = entry.name;
        if (!native_matches_symbol(symbols, name)) {
            if (strncmp(name, "__imp_", 6) || !native_matches_symbol(symbols, name + 6))
                continue;
            name += 6;
        }
        if (entry.storage == 105 ||
            ((entry.storage == 2 || entry.storage == 3) && (entry.section || entry.value))) {
            fprintf(stderr, "native symbol '%s' conflicts with generated code\n", name);
            return 0;
        }
    }
    return 1;
}

static int coff_original_relocations_safe(const CoffObject *object) {
    for (unsigned i = 0; i < object->sections; ++i) {
        const unsigned char *section = object->data + 20 + (size_t)i * 40;
        uint32_t offset = native_u32(section + 24);
        unsigned count = native_u16(section + 32);
        if (native_u16(section + 34) || (native_u32(section + 36) & 0x01000000u) ||
            (count && (!offset || !native_in_range(object->size, offset, (uint64_t)count * 10))))
            return 0;
        for (unsigned j = 0; j < count; ++j)
            if (native_u32(object->data + offset + (size_t)j * 10 + 4) >= object->count)
                return 0;
    }
    return 1;
}

static int coff_identifier(const char *name, int utf8) {
    const unsigned char *p = (const unsigned char *)name;
    if (!p || !*p || !((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                       *p == '_' || (utf8 && *p >= 128)))
        return 0;
    for (++p; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || (utf8 && *p >= 128)))
            return 0;
    return 1;
}

int native_write_coff_witness_assembly(FILE *output, NativeSymbol *symbols,
                                       const char *prefix, const unsigned char marker[32]) {
    if (!output || !symbols || !marker || !coff_identifier(prefix, 0))
        return 0;
    size_t index = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        char alias[128];
        int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, index);
        if (!coff_identifier(symbol->name, 1))
            return 0;
        if (length < 0 || (size_t)length >= sizeof(alias))
            return 0;
        for (NativeSymbol *other = symbols; other != symbol; other = other->next)
            if (!strcmp(other->name, symbol->name))
                return 0;
    }
    if (fputs(".data\n.p2align 3\n.byte ", output) == EOF)
        return 0;
    for (unsigned i = 0; i < 32; ++i)
        if (fprintf(output, "%s%u", i ? "," : "", marker[i]) < 0)
            return 0;
    if (fputc('\n', output) == EOF)
        return 0;
    index = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        int written = symbol->provider_is_dll ?
            fprintf(output, ".quad \"%s\"\n.quad \"__imp_%s\"\n", symbol->name, symbol->name) :
            fprintf(output, ".quad \"%s\"\n.quad \"%s%zu\"\n", symbol->name, prefix, index);
        if (written < 0)
            return 0;
    }
    if (fputs(".byte ", output) == EOF)
        return 0;
    for (unsigned i = 0; i < 32; ++i)
        if (fprintf(output, "%s%u", i ? "," : "", marker[i] ^ 255u) < 0)
            return 0;
    return fputc('\n', output) != EOF && !ferror(output);
}

int native_coff_witness_names_available(const unsigned char *data, size_t size,
                                        const char *prefix, size_t count) {
    CoffObject object;
    if (!data || !prefix || !coff_open(&object, data, size))
        return 0;
    for (uint32_t i = 0; i < object.count;) {
        CoffSymbol entry;
        if (!coff_symbol(&object, i, &entry))
            return 0;
        i += 1 + entry.auxiliary;
        for (size_t j = 0; j < count; ++j) {
            char alias[128];
            int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, j);
            if (length < 0 || (size_t)length >= sizeof(alias) || !strcmp(entry.name, alias))
                return 0;
        }
    }
    return 1;
}

int native_mark_coff_witness_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                    const char *prefix, const size_t *indices,
                                    unsigned char **result, size_t *result_size) {
    CoffObject object;
    const unsigned char **definitions = NULL;
    unsigned char *output = NULL;
    size_t count = 0, name_bytes = 0;
    int ok = 0;
    if (!result || !result_size)
        return 0;
    *result = NULL;
    *result_size = 0;
    if (!data || !symbols || !coff_identifier(prefix, 0))
        return 0;
    if (!coff_open(&object, data, size) || !coff_sections_safe(&object, NULL) ||
        !coff_original_relocations_safe(&object))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->name || count == UINT32_MAX - object.count)
            goto cleanup;
        for (NativeSymbol *other = symbols; other != symbol; other = other->next)
            if (!strcmp(other->name, symbol->name))
                goto cleanup;
        if (indices)
            for (size_t i = 0; i < count; ++i)
                if (indices[i] == indices[count])
                    goto cleanup;
        ++count;
    }
    if (count > SIZE_MAX / sizeof(*definitions) ||
        !(definitions = calloc(count, sizeof(*definitions))))
        goto cleanup;
    for (uint32_t i = 0; i < object.count;) {
        CoffSymbol entry;
        if (!coff_symbol(&object, i, &entry))
            goto cleanup;
        uint32_t position = i;
        i += 1 + entry.auxiliary;
        if (entry.storage == 105) {
            if (entry.auxiliary != 1)
                goto cleanup;
            uint32_t target = native_u32(data + object.offset + (size_t)(position + 1) * 18);
            int primary = 0;
            for (uint32_t j = 0; j < object.count;) {
                CoffSymbol candidate;
                if (!coff_symbol(&object, j, &candidate))
                    goto cleanup;
                if (j == target) {
                    primary = 1;
                    break;
                }
                j += 1 + candidate.auxiliary;
            }
            if (!primary)
                goto cleanup;
        }
        size_t index = 0;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
            char alias[128];
            int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, indices ? indices[index] : index);
            if (length < 0 || (size_t)length >= sizeof(alias) || !strcmp(entry.name, alias))
                goto cleanup;
            if (strcmp(entry.name, symbol->name))
                continue;
            uint32_t definition = position;
            if (entry.storage == 105) {
                const unsigned char *aux = data + object.offset + (size_t)(position + 1) * 18;
                definition = native_u32(aux);
                if (entry.section || entry.value || native_u32(aux + 4) != 3 ||
                    !coff_primary_function(&object, definition))
                    goto cleanup;
            } else if (entry.storage != 2 || (!entry.section && !entry.value)) {
                continue;
            } else if (!coff_function_definition(&object, &entry)) {
                goto cleanup;
            }
            CoffSymbol target;
            if (!coff_symbol(&object, definition, &target) ||
                (native_u32(data + 20 + (size_t)(target.section - 1) * 40 + 36) & 0x1000u) ||
                definitions[index])
                goto cleanup;
            definitions[index] = data + object.offset + (size_t)definition * 18;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        char alias[128];
        int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, indices ? indices[i] : i);
        if (!definitions[i] || length < 0 || (size_t)length >= sizeof(alias) ||
            name_bytes > SIZE_MAX - (size_t)length - 1)
            goto cleanup;
        name_bytes += (size_t)length + 1;
    }
    if (name_bytes > UINT32_MAX - object.string_size || size > UINT32_MAX - 3 ||
        (uint64_t)object.count + count > SIZE_MAX / 18)
        goto cleanup;
    size_t table = (size + 3) & ~(size_t)3;
    size_t symbol_bytes = ((size_t)object.count + count) * 18;
    if (symbol_bytes > SIZE_MAX - table || object.string_size > SIZE_MAX - table - symbol_bytes ||
        name_bytes > SIZE_MAX - table - symbol_bytes - object.string_size)
        goto cleanup;
    size_t strings = table + symbol_bytes;
    size_t total = strings + object.string_size + name_bytes;
    output = calloc(1, total);
    if (!output)
        goto cleanup;
    memcpy(output, data, size);
    memcpy(output + table, data + object.offset, (size_t)object.count * 18);
    memcpy(output + strings, object.strings, object.string_size);
    size_t cursor = object.string_size;
    for (size_t i = 0; i < count; ++i) {
        unsigned char *entry = output + table + ((size_t)object.count + i) * 18;
        memcpy(entry, definitions[i], 18);
        memset(entry, 0, 8);
        put32(entry + 4, (uint32_t)cursor);
        entry[16] = 2;
        entry[17] = 0;
        int length = snprintf((char *)output + strings + cursor, total - strings - cursor,
                              "%s%zu", prefix, indices ? indices[i] : i);
        if (length < 0 || (size_t)length >= total - strings - cursor)
            goto cleanup;
        cursor += (size_t)length + 1;
    }
    put32(output + 8, (uint32_t)table);
    put32(output + 12, object.count + (uint32_t)count);
    put32(output + strings, (uint32_t)cursor);
    *result = output;
    *result_size = total;
    output = NULL;
    ok = 1;
cleanup:
    free(output);
    free(definitions);
    return ok;
}

int native_inspect_coff_archive_member(const unsigned char *data, size_t size, size_t member,
                                       const NativeArchiveIndex *index, size_t index_count,
                                       NativeSymbol *symbols) {
    CoffObject object;
    if (!coff_open(&object, data, size) || !coff_sections_safe(&object, NULL))
        return 0;
    for (uint32_t i = 0; i < object.count;) {
        CoffSymbol entry;
        if (!coff_symbol(&object, i, &entry))
            return 0;
        uint32_t position = i;
        i += 1 + entry.auxiliary;
        if (entry.storage == 105 && native_matches_symbol(symbols, entry.name)) {
            const unsigned char *auxiliary = data + object.offset + (size_t)(position + 1) * 18;
            if (entry.section || entry.value || entry.auxiliary != 1 ||
                native_u32(auxiliary + 4) != 3 ||
                !coff_primary_function(&object, native_u32(auxiliary))) {
                fprintf(stderr, "native symbol '%s' has an unsupported COFF weak alias\n", entry.name);
                return 0;
            }
        } else {
            if (entry.storage != 2 || (!entry.section && !entry.value) ||
                !native_matches_symbol(symbols, entry.name))
                continue;
            if (!coff_function_definition(&object, &entry))
                return native_record_definition(symbols, entry.name, 0);
        }
        if (!native_archive_indexed(index, index_count, entry.name, member)) {
            fprintf(stderr, "native archive index does not expose '%s'\n", entry.name);
            return 0;
        }
        if (!native_record_definition(symbols, entry.name, 1))
            return 0;
    }
    return 1;
}

static int rva_data(const unsigned char *data, size_t size, size_t sections, unsigned count,
                    uint32_t rva, uint64_t needed, const unsigned char **result,
                    size_t *available, int *executable) {
    int found = 0;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char *section = data + sections + (size_t)i * 40;
        uint32_t address = native_u32(section + 12), raw_size = native_u32(section + 16);
        uint32_t raw = native_u32(section + 20);
        if (rva < address || (uint64_t)rva - address >= raw_size)
            continue;
        if (found)
            return 0;
        uint64_t delta = (uint64_t)rva - address;
        if (needed > raw_size - delta || !native_in_range(size, (uint64_t)raw + delta, needed))
            return 0;
        if (result)
            *result = data + raw + (size_t)delta;
        if (available)
            *available = (size_t)(raw_size - delta);
        if (executable)
            *executable = (native_u32(section + 36) & 0x20000000u) != 0;
        found = 1;
    }
    return found;
}

static int pe_ranges_overlap(uint64_t a, uint64_t a_size, uint64_t b, uint64_t b_size) {
    return a < b + b_size && b < a + a_size;
}

static int pe_relocations_overlap(const unsigned char *relocations, size_t size, uint32_t rva, uint64_t length) {
    for (size_t pos = 0; pos < size;) {
        if (size - pos < 8)
            return 1;
        uint32_t page = native_u32(relocations + pos), block = native_u32(relocations + pos + 4);
        if ((page & 0xfff) || block < 8 || (block & 3) || block > size - pos)
            return 1;
        for (size_t at = pos + 8; at < pos + block; at += 2) {
            unsigned entry = native_u16(relocations + at), type = entry >> 12;
            if (!type)
                continue;
            uint64_t target = (uint64_t)page + (entry & 0xfff);
            if (type != 10 || pe_ranges_overlap(target, 8, rva, length))
                return 1;
        }
        pos += block;
    }
    return 0;
}

static int pe_import_slot_matches(const unsigned char *data, size_t size, size_t optional,
                                  size_t sections, unsigned section_count, uint32_t slot, uint32_t thunk,
                                  uint32_t record, size_t record_size, const unsigned char *relocations,
                                  size_t relocation_size, const NativeSymbol *symbol,
                                  NativeImportProviderMatcher matches_provider) {
    uint32_t import_rva = native_u32(data + optional + 120);
    uint32_t import_size = native_u32(data + optional + 124);
    uint32_t iat_rva = native_u32(data + optional + 208);
    uint32_t iat_size = native_u32(data + optional + 212);
    const unsigned char *imports;
    int executable = 0;
    if (!matches_provider || !import_rva || import_size < 20 ||
        !iat_rva || !iat_size ||
        !rva_data(data, size, sections, section_count, iat_rva, iat_size, NULL, NULL, &executable) ||
        executable || pe_ranges_overlap(iat_rva, iat_size, thunk, 6) ||
        pe_ranges_overlap(iat_rva, iat_size, record, record_size) ||
        pe_ranges_overlap(iat_rva, iat_size, import_rva, import_size) ||
        pe_relocations_overlap(relocations, relocation_size, thunk, 6) ||
        pe_relocations_overlap(relocations, relocation_size, import_rva, import_size) ||
        !rva_data(data, size, sections, section_count, import_rva, import_size, &imports, NULL, NULL))
        return 0;
    int found = 0, terminated = 0;
    for (uint64_t pos = 0; pos <= import_size - 20; pos += 20) {
        const unsigned char *entry = imports + (size_t)pos;
        uint32_t original = native_u32(entry), library_rva = native_u32(entry + 12);
        uint32_t first = native_u32(entry + 16);
        if (!original && !native_u32(entry + 4) && !native_u32(entry + 8) && !library_rva && !first) {
            terminated = 1;
            break;
        }
        const unsigned char *library;
        size_t available;
        if (!library_rva || !first || !original ||
            !rva_data(data, size, sections, section_count, library_rva, 1, &library, &available, NULL) ||
            !memchr(library, 0, available))
            return 0;
        size_t library_size = strlen((const char *)library) + 1;
        if (pe_ranges_overlap(iat_rva, iat_size, library_rva, library_size) ||
            pe_relocations_overlap(relocations, relocation_size, library_rva, library_size))
            return 0;
        uint32_t table = original;
        for (uint64_t offset = 0;; offset += 8) {
            const unsigned char *lookup, *iat;
            if ((uint64_t)table + offset > UINT32_MAX || (uint64_t)first + offset > UINT32_MAX ||
                (uint64_t)first + offset < iat_rva ||
                (uint64_t)first + offset + 8 > (uint64_t)iat_rva + iat_size ||
                !rva_data(data, size, sections, section_count, (uint32_t)(table + offset),
                          8, &lookup, NULL, NULL) ||
                !rva_data(data, size, sections, section_count, (uint32_t)(first + offset),
                          8, &iat, NULL, NULL))
                return 0;
            uint64_t value = native_u64(lookup);
            if (!value) {
                if (pe_ranges_overlap(iat_rva, iat_size, table, offset + 8) ||
                    pe_relocations_overlap(relocations, relocation_size, table, offset + 8))
                    return 0;
                break;
            }
            if ((uint32_t)(first + offset) != slot) {
                if (pe_ranges_overlap(first + offset, 8, slot, 8))
                    return 0;
                continue;
            }
            const unsigned char *name;
            if (found || (value & (UINT64_C(1) << 63)) || value > UINT32_MAX - 2 ||
                !rva_data(data, size, sections, section_count, (uint32_t)value + 2,
                          1, &name, &available, NULL) || !memchr(name, 0, available) ||
                strcmp(symbol->name, (const char *)name) ||
                pe_ranges_overlap(iat_rva, iat_size, value, strlen((const char *)name) + 3) ||
                pe_relocations_overlap(relocations, relocation_size, (uint32_t)value,
                                       strlen((const char *)name) + 3) ||
                !matches_provider(symbol, (const char *)library) || native_u64(iat) != value)
                return 0;
            found = 1;
        }
    }
    return terminated && found;
}

static int verify_pe_witness(const unsigned char *data, size_t size, const unsigned char marker[32],
                             size_t count, NativeSymbol *symbols, NativeImportProviderMatcher matches_provider) {
    unsigned char *seen = NULL;
    int ok = 0;
    if (!data || !marker || !count || count > (SIZE_MAX - 64) / 16 ||
        size < 64 || memcmp(data, "MZ", 2))
        return 0;
    size_t bytes = 64 + count * 16;
    uint32_t pe = native_u32(data + 60);
    if (!native_in_range(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4))
        return 0;
    const unsigned char *coff = data + pe + 4;
    unsigned section_count = native_u16(coff + 2), optional_size = native_u16(coff + 16);
    size_t optional = (size_t)pe + 24, sections = optional + optional_size;
    if (native_u16(coff) != 0x8664 || (native_u16(coff + 18) & 1) ||
        !section_count || section_count > 96 || optional_size < 160 ||
        !native_in_range(size, optional, optional_size) || native_u16(data + optional) != 0x20b ||
        !(native_u16(data + optional + 70) & 0x40) || native_u32(data + optional + 108) < 6 ||
        !native_in_range(size, sections, (uint64_t)section_count * 40))
        return 0;
    uint32_t image_size = native_u32(data + optional + 56), headers_size = native_u32(data + optional + 60);
    uint64_t image_base = native_u64(data + optional + 24);
    if (!image_size || !headers_size || headers_size > size || headers_size > image_size ||
        sections + (uint64_t)section_count * 40 > headers_size ||
        image_base > UINT64_MAX - image_size)
        return 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *section = data + sections + (size_t)i * 40;
        uint32_t address = native_u32(section + 12), raw_size = native_u32(section + 16);
        uint32_t raw = native_u32(section + 20), virtual_size = native_u32(section + 8);
        uint32_t span = virtual_size > raw_size ? virtual_size : raw_size;
        if (!native_in_range(size, raw, raw_size) ||
            (span && (address < headers_size || (uint64_t)address + span > image_size)) ||
            (raw_size && raw < headers_size))
            return 0;
        for (unsigned j = 0; j < i; ++j) {
            const unsigned char *other = data + sections + (size_t)j * 40;
            uint32_t other_address = native_u32(other + 12), other_raw = native_u32(other + 20);
            uint32_t other_raw_size = native_u32(other + 16), other_virtual = native_u32(other + 8);
            uint32_t other_span = other_virtual > other_raw_size ? other_virtual : other_raw_size;
            if ((span && other_span && address < (uint64_t)other_address + other_span &&
                 other_address < (uint64_t)address + span) ||
                (raw_size && other_raw_size && raw < (uint64_t)other_raw + other_raw_size &&
                 other_raw < (uint64_t)raw + raw_size))
                return 0;
        }
    }
    if (bytes > size)
        return 0;
    size_t marker_offset = SIZE_MAX;
    for (size_t i = 0; i <= size - bytes; ++i) {
        if (memcmp(data + i, marker, 32))
            continue;
        size_t j = 0;
        while (j < 32 && data[i + 32 + count * 16 + j] == (unsigned char)(marker[j] ^ 0xff))
            ++j;
        if (j == 32) {
            if (marker_offset != SIZE_MAX)
                return 0;
            marker_offset = i;
        }
    }
    if (marker_offset == SIZE_MAX)
        return 0;
    uint32_t record_rva = 0;
    unsigned matches = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *section = data + sections + (size_t)i * 40;
        uint32_t raw = native_u32(section + 20), raw_size = native_u32(section + 16);
        if (marker_offset < raw || marker_offset - raw > raw_size ||
            bytes > raw_size - (marker_offset - raw))
            continue;
        unsigned flags = native_u32(section + 36);
        uint64_t address = (uint64_t)native_u32(section + 12) + marker_offset - raw;
        uint32_t virtual_size = native_u32(section + 8);
        if (!(flags & 0x40000000u) || (flags & 0x02000000u) ||
            marker_offset - raw > virtual_size || bytes > virtual_size - (marker_offset - raw) ||
            address > UINT32_MAX || (address + 32) % 8)
            return 0;
        record_rva = (uint32_t)address;
        ++matches;
    }
    if (matches != 1 || (uint64_t)record_rva + bytes > image_size)
        return 0;
    const unsigned char *record;
    if (!rva_data(data, size, sections, section_count, record_rva, bytes, &record, NULL, NULL) ||
        record != data + marker_offset)
        return 0;
    uint32_t reloc_rva = native_u32(data + optional + 152);
    uint32_t reloc_size = native_u32(data + optional + 156);
    const unsigned char *relocations;
    if (!reloc_rva || !reloc_size ||
        ((uint64_t)reloc_rva < (uint64_t)record_rva + bytes &&
         (uint64_t)record_rva < (uint64_t)reloc_rva + reloc_size) ||
        !rva_data(data, size, sections, section_count, reloc_rva, reloc_size, &relocations, NULL, NULL))
        return 0;
    NativeSymbol *symbol = symbols;
    for (size_t i = 0; i < count; ++i, symbol = symbol ? symbol->next : NULL) {
        uint64_t value = native_u64(record + 32 + i * 16);
        uint64_t provider = native_u64(record + 40 + i * 16);
        int executable = 0;
        if (value < image_base || value - image_base > UINT32_MAX ||
            !rva_data(data, size, sections, section_count, (uint32_t)(value - image_base),
                      1, NULL, NULL, &executable) || !executable)
            return 0;
        if (symbol && symbol->provider_is_dll) {
            const unsigned char *thunk;
            uint32_t rva = (uint32_t)(value - image_base);
            if (optional_size < 216 || native_u32(data + optional + 108) < 13 ||
                provider < image_base || provider - image_base > UINT32_MAX ||
                !rva_data(data, size, sections, section_count, rva, 6, &thunk, NULL, &executable) ||
                !executable || thunk[0] != 0xff || thunk[1] != 0x25)
                return 0;
            uint32_t displacement = native_u32(thunk + 2);
            int64_t signed_displacement = displacement <= INT32_MAX ?
                                          displacement : (int64_t)displacement - INT64_C(0x100000000);
            int64_t target = (int64_t)rva + 6 + signed_displacement;
            if (target < 0 || target > UINT32_MAX || (uint32_t)target != provider - image_base ||
                !pe_import_slot_matches(data, size, optional, sections, section_count,
                                        (uint32_t)target, rva, record_rva, bytes, relocations, reloc_size,
                                        symbol, matches_provider))
                return 0;
        } else if (value != provider) {
            return 0;
        }
        int in_virtual_section = 0;
        for (unsigned j = 0; j < section_count; ++j) {
            const unsigned char *section = data + sections + (size_t)j * 40;
            uint32_t address = native_u32(section + 12), virtual_size = native_u32(section + 8);
            uint64_t rva = value - image_base;
            uint32_t needed = symbol && symbol->provider_is_dll ? 6 : 1;
            if (rva >= address && rva - address <= virtual_size &&
                needed <= virtual_size - (rva - address))
                in_virtual_section = 1;
        }
        if (!in_virtual_section)
            return 0;
    }
    seen = calloc(count * 2, 1);
    if (!seen)
        return 0;
    for (size_t pos = 0; pos < reloc_size;) {
        if (reloc_size - pos < 8)
            goto cleanup;
        uint32_t page = native_u32(relocations + pos), block = native_u32(relocations + pos + 4);
        if ((page & 0xfff) || block < 8 || (block & 3) || block > reloc_size - pos)
            goto cleanup;
        for (size_t at = pos + 8; at < pos + block; at += 2) {
            unsigned entry = native_u16(relocations + at), type = entry >> 12;
            if (!type)
                continue;
            uint64_t target = (uint64_t)page + (entry & 0xfff);
            if (type != 10 || target < headers_size || target + 8 > image_size ||
                (target < (uint64_t)reloc_rva + reloc_size && target + 8 > reloc_rva))
                goto cleanup;
            if (target < (uint64_t)record_rva + bytes && target + 8 > record_rva) {
                uint64_t first = (uint64_t)record_rva + 32;
                if (target < first || target >= first + count * 16 || (target - first) % 8)
                    goto cleanup;
                size_t index = (size_t)((target - first) / 8);
                if (seen[index]++)
                    goto cleanup;
            }
        }
        pos += block;
    }
    for (size_t i = 0; i < count * 2; ++i)
        if (!seen[i])
            goto cleanup;
    ok = 1;
cleanup:
    free(seen);
    return ok;
}

int native_verify_pe_witness(const unsigned char *data, size_t size,
                             const unsigned char marker[32], size_t count) {
    return verify_pe_witness(data, size, marker, count, NULL, NULL);
}

int native_verify_pe_provider_witness(const unsigned char *data, size_t size,
                                      const unsigned char marker[32], NativeSymbol *symbols,
                                      NativeImportProviderMatcher matches_provider) {
    size_t count = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->name || (symbol->provider_is_dll && !matches_provider) || count == SIZE_MAX)
            return 0;
        ++count;
    }
    return verify_pe_witness(data, size, marker, count, symbols, matches_provider);
}

static void put32(unsigned char *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(value >> (i * 8));
}

static void put16(unsigned char *p, uint16_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static int pe_align_u32(uint64_t value, uint32_t alignment, uint32_t *result) {
    if (!alignment || (alignment & (alignment - 1)) ||
        value > UINT32_MAX - (uint64_t)(alignment - 1))
        return 0;
    *result = (uint32_t)((value + alignment - 1) & ~((uint64_t)alignment - 1));
    return 1;
}

int native_rename_dll(unsigned char **data_pointer, size_t *size_pointer, const char *name) {
    if (!data_pointer || !*data_pointer || !size_pointer || !name || !*name)
        return 0;
    unsigned char *data = *data_pointer;
    size_t size = *size_pointer, name_size = strlen(name) + 1;
    if (size < 64 || memcmp(data, "MZ", 2) || name_size > UINT32_MAX)
        return 0;
    uint32_t pe = native_u32(data + 60);
    if (!native_in_range(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4))
        return 0;
    const unsigned char *coff = data + pe + 4;
    unsigned section_count = native_u16(coff + 2), optional_size = native_u16(coff + 16);
    size_t optional = (size_t)pe + 24, section_table = optional + optional_size;
    if (!(native_u16(coff + 18) & 0x2000) ||
        !section_count || optional_size < 120 || !native_in_range(size, optional, optional_size) ||
        native_u16(data + optional) != 0x20b || native_u32(data + optional + 108) < 1 ||
        !native_in_range(size, section_table, (uint64_t)section_count * 40))
        return 0;
    uint32_t export_rva = native_u32(data + optional + 112);
    uint32_t export_size = native_u32(data + optional + 116);
    const unsigned char *exports;
    if (!export_rva || export_size < 40 ||
        !rva_data(data, size, section_table, section_count, export_rva, export_size,
                  &exports, NULL, NULL))
        return 0;
    uint32_t old_name_rva = native_u32(exports + 12);
    const unsigned char *old_name;
    size_t old_available;
    if (!old_name_rva || !rva_data(data, size, section_table, section_count, old_name_rva, 1,
                                   &old_name, &old_available, NULL))
        return 0;
    const unsigned char *old_end = memchr(old_name, 0, old_available);
    if (!old_end)
        return 0;
    size_t old_size = (size_t)(old_end - old_name) + 1;
    if (name_size <= old_size) {
        unsigned char *writable = (unsigned char *)old_name;
        memcpy(writable, name, name_size);
        memset(writable + name_size, 0, old_size - name_size);
        return 1;
    }
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *section = data + section_table + (size_t)i * 40;
        uint32_t virtual_size = native_u32(section + 8), virtual_address = native_u32(section + 12);
        uint32_t raw_size = native_u32(section + 16), raw_offset = native_u32(section + 20);
        if (virtual_size > raw_size || name_size > raw_size - virtual_size ||
            (uint64_t)virtual_address + virtual_size + name_size > UINT32_MAX ||
            !native_in_range(size, raw_offset, raw_size))
            continue;
        unsigned char *padding = data + raw_offset + virtual_size;
        int unused = 1;
        for (size_t j = 0; j < name_size; ++j)
            if (padding[j]) {
                unused = 0;
                break;
            }
        if (!unused)
            continue;
        memcpy(padding, name, name_size);
        put32((unsigned char *)exports + 12, virtual_address + virtual_size);
        return 1;
    }

    uint32_t section_alignment = native_u32(data + optional + 32);
    uint32_t file_alignment = native_u32(data + optional + 36);
    uint32_t headers_size = native_u32(data + optional + 60);
    size_t new_header = section_table + (size_t)section_count * 40;
    if (section_count == UINT16_MAX || !native_in_range(size, section_table, (uint64_t)section_count * 40) ||
        new_header > headers_size || 40 > headers_size - new_header)
        return 0;
    uint32_t first_raw = UINT32_MAX;
    uint64_t virtual_end = 0;
    for (unsigned i = 0; i < section_count; ++i) {
        const unsigned char *section = data + section_table + (size_t)i * 40;
        uint32_t virtual_size = native_u32(section + 8), virtual_address = native_u32(section + 12);
        uint32_t raw_size = native_u32(section + 16), raw_offset = native_u32(section + 20);
        uint64_t section_end = (uint64_t)virtual_address +
                               (virtual_size > raw_size ? virtual_size : raw_size);
        if (section_end > UINT32_MAX || (raw_size && !native_in_range(size, raw_offset, raw_size)))
            return 0;
        if (section_end > virtual_end)
            virtual_end = section_end;
        if (raw_size && raw_offset < first_raw)
            first_raw = raw_offset;
    }
    if (new_header > first_raw || 40 > first_raw - new_header ||
        !section_alignment || !file_alignment)
        return 0;
    uint32_t virtual_address, raw_offset, raw_size, image_size;
    if (!pe_align_u32(virtual_end, section_alignment, &virtual_address) ||
        !pe_align_u32(size, file_alignment, &raw_offset) ||
        !pe_align_u32(name_size, file_alignment, &raw_size) ||
        !pe_align_u32((uint64_t)virtual_address + name_size, section_alignment, &image_size))
        return 0;
    uint64_t new_size = (uint64_t)raw_offset + raw_size;
    if (new_size > SIZE_MAX || new_size > UINT32_MAX ||
        (uint64_t)virtual_address + name_size > UINT32_MAX)
        return 0;
    size_t export_offset = (size_t)(exports - data);
    unsigned char *resized = realloc(data, (size_t)new_size);
    if (!resized)
        return 0;
    memset(resized + size, 0, (size_t)new_size - size);
    memcpy(resized + raw_offset, name, name_size);
    unsigned char *header = resized + new_header;
    memset(header, 0, 40);
    memcpy(header, ".meodll", 7);
    put32(header + 8, (uint32_t)name_size);
    put32(header + 12, virtual_address);
    put32(header + 16, raw_size);
    put32(header + 20, raw_offset);
    put32(header + 36, 0x40000040u);
    put16(resized + pe + 6, (uint16_t)(section_count + 1));
    put32(resized + optional + 56, image_size);
    put32(resized + export_offset + 12, virtual_address);
    *data_pointer = resized;
    *size_pointer = (size_t)new_size;
    return 1;
}

static int overlaps(const unsigned char *a, size_t a_size, const unsigned char *b, size_t b_size) {
    return a < b + b_size && b < a + a_size;
}

int native_isolate_dll_exports(unsigned char *data, size_t size, NativeSymbol *symbols) {
    if (!symbols || size < 64 || memcmp(data, "MZ", 2))
        return 0;
    uint32_t pe = native_u32(data + 60);
    if (!native_in_range(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4))
        return 0;
    const unsigned char *coff = data + pe + 4;
    unsigned count = native_u16(coff + 2), optional_size = native_u16(coff + 16);
    size_t optional = (size_t)pe + 24, sections = optional + optional_size;
    if (native_u16(coff) != 0x8664 || !(native_u16(coff + 18) & 0x2000) ||
        !count || optional_size < 120 || !native_in_range(size, optional, optional_size) ||
        native_u16(data + optional) != 0x20b || native_u32(data + optional + 108) < 1 ||
        !native_in_range(size, sections, (uint64_t)count * 40))
        return 0;
    uint32_t export_rva = native_u32(data + optional + 112);
    uint32_t export_size = native_u32(data + optional + 116);
    const unsigned char *exports, *functions, *names, *ordinals;
    if (!export_rva || export_size < 40 ||
        !rva_data(data, size, sections, count, export_rva, export_size, &exports, NULL, NULL))
        return 0;
    uint32_t function_count = native_u32(exports + 20), name_count = native_u32(exports + 24);
    if (!function_count || !name_count ||
        !rva_data(data, size, sections, count, native_u32(exports + 28),
                  (uint64_t)function_count * 4, &functions, NULL, NULL) ||
        !rva_data(data, size, sections, count, native_u32(exports + 32),
                  (uint64_t)name_count * 4, &names, NULL, NULL) ||
        !rva_data(data, size, sections, count, native_u32(exports + 36),
                  (uint64_t)name_count * 2, &ordinals, NULL, NULL))
        return 0;
    size_t functions_size = (size_t)function_count * 4;
    size_t names_size = (size_t)name_count * 4, ordinals_size = (size_t)name_count * 2;
    if (overlaps(exports, 40, functions, functions_size) ||
        overlaps(exports, 40, names, names_size) || overlaps(exports, 40, ordinals, ordinals_size) ||
        overlaps(functions, functions_size, names, names_size) ||
        overlaps(functions, functions_size, ordinals, ordinals_size) ||
        overlaps(names, names_size, ordinals, ordinals_size))
        return 0;
    unsigned char *keep = calloc(function_count, 1);
    if (!keep)
        return 0;
    int ok = 0;
    for (uint32_t i = 0; i < name_count; ++i) {
        uint16_t ordinal = native_u16(ordinals + (size_t)i * 2);
        const unsigned char *name;
        size_t available;
        if (ordinal >= function_count ||
            !rva_data(data, size, sections, count, native_u32(names + (size_t)i * 4),
                      1, &name, &available, NULL) || !memchr(name, 0, available))
            goto cleanup;
        size_t name_size = strlen((const char *)name) + 1;
        if (overlaps(name, name_size, exports, 40) ||
            overlaps(name, name_size, functions, functions_size) ||
            overlaps(name, name_size, names, names_size) ||
            overlaps(name, name_size, ordinals, ordinals_size))
            goto cleanup;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
            if (strcmp(symbol->name, (const char *)name))
                continue;
            uint32_t target = native_u32(functions + (size_t)ordinal * 4);
            int executable = 0;
            if (symbol->linked_import || !target ||
                ((uint64_t)target >= export_rva && (uint64_t)target < (uint64_t)export_rva + export_size) ||
                !rva_data(data, size, sections, count, target, 1, NULL, NULL, &executable) || !executable)
                goto cleanup;
            symbol->linked_import = 1;
            keep[ordinal] = 1;
        }
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!symbol->linked_import)
            goto cleanup;
    uint32_t retained = 0;
    for (uint32_t i = 0; i < name_count; ++i) {
        const unsigned char *name;
        size_t available;
        if (!rva_data(data, size, sections, count, native_u32(names + (size_t)i * 4),
                      1, &name, &available, NULL))
            goto cleanup;
        if (native_matches_symbol(symbols, (const char *)name)) {
            put32(data + (names - data) + (size_t)retained * 4, native_u32(names + (size_t)i * 4));
            put16(data + (ordinals - data) + (size_t)retained * 2, native_u16(ordinals + (size_t)i * 2));
            ++retained;
        }
    }
    for (uint32_t i = 0; i < function_count; ++i)
        if (!keep[i])
            put32(data + (functions - data) + (size_t)i * 4, 0);
    put32(data + (exports - data) + 24, retained);
    ok = 1;
cleanup:
    free(keep);
    return ok;
}

int native_inspect_dll(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    if (size < 64 || memcmp(data, "MZ", 2))
        return 0;
    uint32_t pe = native_u32(data + 60);
    if (!native_in_range(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4))
        return 0;
    const unsigned char *coff = data + pe + 4;
    unsigned section_count = native_u16(coff + 2), optional_size = native_u16(coff + 16);
    size_t optional = (size_t)pe + 24;
    if (native_u16(coff) != 0x8664 || !(native_u16(coff + 18) & 0x2000) ||
        !section_count || optional_size < 120 || !native_in_range(size, optional, optional_size) ||
        native_u16(data + optional) != 0x20b || native_u32(data + optional + 108) < 1)
        return 0;
    size_t sections = optional + optional_size;
    if (!native_in_range(size, sections, (uint64_t)section_count * 40))
        return 0;
    for (unsigned i = 0; i < section_count; i++) {
        const unsigned char *section = data + sections + (size_t)i * 40;
        if (!native_in_range(size, native_u32(section + 20), native_u32(section + 16)) ||
            (uint64_t)native_u32(section + 12) + native_u32(section + 16) > UINT64_C(0x100000000))
            return 0;
    }
    uint32_t export_rva = native_u32(data + optional + 112);
    uint32_t export_size = native_u32(data + optional + 116);
    if (!export_rva && !export_size)
        return 1;
    const unsigned char *exports;
    if (!export_rva || export_size < 40 ||
        !rva_data(data, size, sections, section_count, export_rva, export_size, &exports, NULL, NULL))
        return 0;
    uint32_t function_count = native_u32(exports + 20), name_count = native_u32(exports + 24);
    uint32_t function_rva = native_u32(exports + 28), name_rva = native_u32(exports + 32);
    uint32_t ordinal_rva = native_u32(exports + 36);
    const unsigned char *functions, *names, *ordinals;
    if (!name_count)
        return 1;
    if (!function_count ||
        !rva_data(data, size, sections, section_count, function_rva,
                  (uint64_t)function_count * 4, &functions, NULL, NULL) ||
        !rva_data(data, size, sections, section_count, name_rva,
                  (uint64_t)name_count * 4, &names, NULL, NULL) ||
        !rva_data(data, size, sections, section_count, ordinal_rva,
                  (uint64_t)name_count * 2, &ordinals, NULL, NULL))
        return 0;
    for (uint32_t i = 0; i < name_count; i++) {
        uint16_t ordinal = native_u16(ordinals + (size_t)i * 2);
        const unsigned char *name;
        size_t available;
        if (ordinal >= function_count ||
            !rva_data(data, size, sections, section_count, native_u32(names + (size_t)i * 4),
                      1, &name, &available, NULL) || !memchr(name, 0, available))
            return 0;
        if (!native_matches_symbol(symbols, (const char *)name))
            continue;
        uint32_t target = native_u32(functions + (size_t)ordinal * 4);
        if ((uint64_t)target >= export_rva && (uint64_t)target < (uint64_t)export_rva + export_size) {
            fprintf(stderr, "forwarded DLL export '%s' is not yet supported\n", name);
            return 0;
        }
        int executable = 0;
        if (!target || !rva_data(data, size, sections, section_count, target, 1, NULL, NULL, &executable))
            return 0;
        if (!native_record_definition(symbols, (const char *)name, executable))
            return 0;
    }
    return 1;
}

int native_inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                      NativeImportProviderMatcher matches_provider) {
    if (size < 64 || memcmp(data, "MZ", 2))
        return 0;
    uint32_t pe = native_u32(data + 60);
    if (!native_in_range(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4))
        return 0;
    const unsigned char *coff = data + pe + 4;
    unsigned section_count = native_u16(coff + 2), optional_size = native_u16(coff + 16);
    size_t optional = (size_t)pe + 24, sections = optional + optional_size;
    if (native_u16(coff) != 0x8664 || !section_count || optional_size < 128 ||
        !native_in_range(size, optional, optional_size) || native_u16(data + optional) != 0x20b ||
        native_u32(data + optional + 108) < 2 ||
        !native_in_range(size, sections, (uint64_t)section_count * 40))
        return 0;
    for (unsigned i = 0; i < section_count; i++) {
        const unsigned char *section = data + sections + (size_t)i * 40;
        if (!native_in_range(size, native_u32(section + 20), native_u32(section + 16)) ||
            (uint64_t)native_u32(section + 12) + native_u32(section + 16) > UINT64_C(0x100000000))
            return 0;
    }
    uint32_t import_rva = native_u32(data + optional + 120);
    uint32_t import_size = native_u32(data + optional + 124);
    if (import_rva || import_size) {
        const unsigned char *imports;
        if (!import_rva || import_size < 20 ||
            !rva_data(data, size, sections, section_count, import_rva, import_size,
                      &imports, NULL, NULL))
            return 0;
        int terminated = 0;
        for (uint64_t pos = 0; pos <= import_size - 20; pos += 20) {
            const unsigned char *entry = imports + (size_t)pos;
            uint32_t original = native_u32(entry), name_rva = native_u32(entry + 12);
            uint32_t first = native_u32(entry + 16);
            if (!original && !native_u32(entry + 4) && !native_u32(entry + 8) &&
                !name_rva && !first) {
                terminated = 1;
                break;
            }
            const unsigned char *library;
            size_t available;
            if (!name_rva || !(original || first) ||
                !rva_data(data, size, sections, section_count, name_rva, 1, &library, &available, NULL) ||
                !memchr(library, 0, available))
                return 0;
            uint32_t table_rva = original ? original : first;
            for (uint64_t offset = 0;; offset += 8) {
                const unsigned char *thunk, *name;
                if ((uint64_t)table_rva + offset > UINT32_MAX ||
                    !rva_data(data, size, sections, section_count, (uint32_t)(table_rva + offset),
                              8, &thunk, NULL, NULL))
                    return 0;
                uint64_t value = native_u64(thunk);
                if (!value)
                    break;
                if (value & (UINT64_C(1) << 63))
                    continue;
                if (value > UINT32_MAX - 2 ||
                    !rva_data(data, size, sections, section_count, (uint32_t)value + 2,
                              1, &name, &available, NULL) ||
                    !memchr(name, 0, available))
                    return 0;
                for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
                    if (strcmp(symbol->name, (const char *)name))
                        continue;
                    if (!symbol->provider_is_dll || !matches_provider ||
                        !matches_provider(symbol, (const char *)library)) {
                        fprintf(stderr, "native symbol '%s' was linked from an unexpected DLL\n", symbol->name);
                        return 0;
                    }
                    symbol->linked_import = 1;
                }
            }
        }
        if (!terminated)
            return 0;
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (symbol->called && symbol->provider_is_dll && !symbol->linked_import) {
            fprintf(stderr, "native symbol '%s' was not linked from its explicit DLL\n", symbol->name);
            return 0;
        }
    return 1;
}

