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

static int coff_archive_sections_safe(const CoffObject *object) {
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
            fputs("native COFF archive contains unsupported linker directives\n", stderr);
            return 0;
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

int native_inspect_coff_archive_member(const unsigned char *data, size_t size, size_t member,
                                       const NativeArchiveIndex *index, size_t index_count,
                                       NativeSymbol *symbols) {
    CoffObject object;
    if (!coff_open(&object, data, size) || !coff_archive_sections_safe(&object))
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

static void put32(unsigned char *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(value >> (i * 8));
}

static void put16(unsigned char *p, uint16_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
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

