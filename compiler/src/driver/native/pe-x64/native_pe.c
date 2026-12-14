#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../../host/windows/native_library_internal.h"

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

static int matches_provider_name(const wchar_t *path, const char *name) {
    const wchar_t *leaf = wcsrchr(path, L'\\');
    UINT codepage = GetACP();
    BOOL used_default = FALSE;
    BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
    DWORD flags = codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
    leaf = leaf ? leaf + 1 : path;
    int length = WideCharToMultiByte(codepage, flags, leaf, -1, NULL, 0, NULL, used);
    char *encoded = length ? malloc((size_t)length) : NULL;
    int matches = encoded && !used_default &&
                  WideCharToMultiByte(codepage, flags, leaf, -1, encoded, length, NULL, used) &&
                  !used_default && !_stricmp(encoded, name);
    free(encoded);
    return matches;
}

int native_inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols) {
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
                    if (!symbol->provider_is_dll || !symbol->provider_path ||
                        !matches_provider_name(symbol->provider_path, (const char *)library)) {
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

