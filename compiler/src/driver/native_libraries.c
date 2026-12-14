#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "native_internal.h"
#include "native_libraries.h"

typedef struct ArchiveMember {
    size_t header, offset, size, long_name;
} ArchiveMember;

typedef struct ArchiveIndex {
    const char *name;
    uint32_t member;
} ArchiveIndex;

static int matches_symbol(NativeSymbol *symbols, const char *name) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!strcmp(symbol->name, name))
            return 1;
    return 0;
}

static int record_definition(NativeSymbol *symbols, const char *name, int function) {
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

static int inspect_dll(const unsigned char *data, size_t size, NativeSymbol *symbols) {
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
        if (!matches_symbol(symbols, (const char *)name))
            continue;
        uint32_t target = native_u32(functions + (size_t)ordinal * 4);
        if ((uint64_t)target >= export_rva && (uint64_t)target < (uint64_t)export_rva + export_size) {
            fprintf(stderr, "forwarded DLL export '%s' is not yet supported\n", name);
            return 0;
        }
        int executable = 0;
        if (!target || !rva_data(data, size, sections, section_count, target, 1, NULL, NULL, &executable))
            return 0;
        if (!record_definition(symbols, (const char *)name, executable))
            return 0;
    }
    return 1;
}

static uint32_t big32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int indexed(const ArchiveIndex *index, size_t count, const char *name, size_t member) {
    unsigned matches = 0;
    for (size_t i = 0; i < count; i++)
        if (!strcmp(index[i].name, name)) {
            if (index[i].member != member || ++matches > 1)
                return 0;
        }
    return matches == 1;
}

static int inspect_elf(const unsigned char *data, size_t size, size_t member_offset,
                       const ArchiveIndex *index, size_t index_count, NativeSymbol *symbols,
                       int runtime_check) {
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        native_u16(data + 16) != 1 || native_u16(data + 18) != 62)
        return 0;
    uint64_t table = native_u64(data + 40);
    uint16_t stride = native_u16(data + 58), count = native_u16(data + 60);
    if (stride < 64 || !count || !native_in_range(size, table, (uint64_t)stride * count))
        return 0;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char *section = data + (size_t)table + (size_t)i * stride;
        uint32_t kind = native_u32(section + 4);
        uint64_t offset = native_u64(section + 24), bytes = native_u64(section + 32);
        if (kind != 8 && !native_in_range(size, offset, bytes))
            return 0;
        if (kind != 2)
            continue;
        uint64_t symbol_stride = native_u64(section + 56);
        uint32_t strings_index = native_u32(section + 40);
        if (symbol_stride < 24 || bytes % symbol_stride || strings_index >= count)
            return 0;
        const unsigned char *strings = data + (size_t)table + (size_t)strings_index * stride;
        uint64_t strings_offset = native_u64(strings + 24), strings_size = native_u64(strings + 32);
        if (native_u32(strings + 4) != 3 || !native_in_range(size, strings_offset, strings_size))
            return 0;
        for (uint64_t pos = 0; pos < bytes; pos += symbol_stride) {
            const unsigned char *entry = data + (size_t)(offset + pos);
            uint32_t name_offset = native_u32(entry);
            if (name_offset >= strings_size)
                return 0;
            const char *name = (const char *)(data + (size_t)strings_offset + name_offset);
            if (!memchr(name, 0, (size_t)(strings_size - name_offset)))
                return 0;
            unsigned binding = entry[4] >> 4, type = entry[4] & 15;
            uint16_t section_index = native_u16(entry + 6);
            if ((binding != 1 && binding != 2) || !section_index || !matches_symbol(symbols, name))
                continue;
            if (runtime_check) {
                fprintf(stderr, "native symbol '%s' conflicts with the bundled TCC runtime\n", name);
                return 0;
            }
            if (section_index >= count)
                return 0;
            const unsigned char *target = data + (size_t)table + (size_t)section_index * stride;
            uint64_t value = native_u64(entry + 8), symbol_size = native_u64(entry + 16);
            uint64_t target_size = native_u64(target + 32);
            int function = type == 2 && native_u32(target + 4) != 8 &&
                           (native_u64(target + 8) & 4) != 0 &&
                           value < target_size && symbol_size <= target_size - value;
            if (!function)
                return record_definition(symbols, name, 0);
            if (!indexed(index, index_count, name, member_offset)) {
                fprintf(stderr, "native archive index does not expose '%s'\n", name);
                return 0;
            }
            if (!record_definition(symbols, name, 1))
                return 0;
        }
    }
    return 1;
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

static int inspect_archive(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    ArchiveMember *members = NULL;
    ArchiveIndex *index = NULL;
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
        index[index_count++] = (ArchiveIndex){(const char *)(table + cursor), offset};
        cursor = (size_t)(end - table) + 1;
    }
    for (size_t i = 0; i < member_count; i++)
        if (!inspect_elf(data + members[i].offset, members[i].size, members[i].header,
                         index, index_count, symbols, 0))
            goto cleanup;
    ok = 1;
cleanup:
    free(index);
    free(members);
    return ok;
}

typedef struct LibraryIdentity {
    DWORD volume, high, low;
    const wchar_t *path;
} LibraryIdentity;

typedef struct SnapshotItem {
    wchar_t *directory;
    HANDLE directory_handle, file_handle;
    int file_created, directory_created, is_dll;
} SnapshotItem;

struct Vo4NativeSnapshots {
    wchar_t root[MAX_PATH];
    HANDLE root_handle;
    int root_created;
    wchar_t **paths, **arguments;
    wchar_t *runtime_paths[4], *runtime_arguments[4];
    HANDLE runtime_handles[4];
    NativeSymbol *symbols;
    SnapshotItem *items;
    size_t count;
};

static wchar_t *copy_wide(const wchar_t *text) {
    size_t length = wcslen(text) + 1;
    wchar_t *copy = malloc(length * sizeof(*copy));
    if (copy)
        memcpy(copy, text, length * sizeof(*copy));
    return copy;
}

void vo4_release_native_snapshots(Vo4NativeSnapshots *snapshots) {
    if (!snapshots)
        return;
    for (size_t i = 0; i < 4; i++) {
        if (snapshots->runtime_handles[i] && !CloseHandle(snapshots->runtime_handles[i]))
            fputs("could not close staged TCC runtime file\n", stderr);
        if (snapshots->runtime_handles[i] && !DeleteFileW(snapshots->runtime_paths[i]))
            fprintf(stderr, "could not remove staged TCC runtime file (Windows error %lu)\n", GetLastError());
        free(snapshots->runtime_paths[i]);
        free(snapshots->runtime_arguments[i]);
    }
    for (size_t i = 0; i < snapshots->count; i++) {
        SnapshotItem *item = &snapshots->items[i];
        if (item->file_handle && !CloseHandle(item->file_handle))
            fputs("could not close staged native library\n", stderr);
        if (item->file_created && !DeleteFileW(snapshots->paths[i]))
            fprintf(stderr, "could not remove staged native library (Windows error %lu)\n", GetLastError());
        if (item->directory_handle && !CloseHandle(item->directory_handle))
            fputs("could not close native staging directory\n", stderr);
        if (item->directory_created && !RemoveDirectoryW(item->directory))
            fprintf(stderr, "could not remove native staging directory (Windows error %lu)\n", GetLastError());
        free(snapshots->paths[i]);
        free(snapshots->arguments[i]);
        free(item->directory);
    }
    if (snapshots->root_handle && !CloseHandle(snapshots->root_handle))
        fputs("could not close native staging root\n", stderr);
    if (snapshots->root_created && !RemoveDirectoryW(snapshots->root))
        fprintf(stderr, "could not remove native staging root (Windows error %lu)\n", GetLastError());
    free(snapshots->paths);
    free(snapshots->arguments);
    free(snapshots->items);
    native_free_symbols(snapshots->symbols);
    free(snapshots);
}

const wchar_t **vo4_snapshot_paths(Vo4NativeSnapshots *snapshots) {
    return (const wchar_t **)snapshots->paths;
}

const wchar_t **vo4_snapshot_arguments(Vo4NativeSnapshots *snapshots) {
    return (const wchar_t **)snapshots->arguments;
}

size_t vo4_snapshot_count(Vo4NativeSnapshots *snapshots) {
    return snapshots ? snapshots->count : 0;
}

const wchar_t **vo4_native_runtime_arguments(Vo4NativeSnapshots *snapshots) {
    return (const wchar_t **)snapshots->runtime_arguments;
}

static int write_snapshot_bytes(HANDLE file, const void *buffer, size_t size) {
    const unsigned char *data = buffer;
    while (size) {
        DWORD chunk = size > 1048576 ? 1048576 : (DWORD)size, written;
        if (!WriteFile(file, data, chunk, &written, NULL) || written != chunk)
            return 0;
        data += chunk;
        size -= chunk;
    }
    return 1;
}

static int check_runtime_conflicts(const wchar_t *path, NativeSymbol *symbols, int archive) {
    FILE *file = _wfopen(path, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length &&
        (archive ? inspect_archive(data, (size_t)length, symbols) :
                   inspect_elf(data, (size_t)length, 0, NULL, 0, symbols, 1))) {
        ok = 1;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions) {
                fprintf(stderr, "native symbol '%s' conflicts with the bundled TCC runtime\n", symbol->name);
                ok = 0;
            }
    }
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not safely resolve native symbols against the bundled TCC runtime\n", stderr);
    return ok;
}

int vo4_prepare_native_runtime(Vo4NativeSnapshots *snapshots, FILE *symbol_file) {
    static const wchar_t *names[] = {L"crt1.o", L"msvcrt.def", L"kernel32.def", L"libtcc1.a"};
    NativeSymbol *symbols = NULL;
    wchar_t backend[32768], path[MAX_PATH], argument[MAX_PATH];
    DWORD length = GetModuleFileNameW(NULL, backend, 32768);
    int ok = 0;
    if (!native_read_symbols(symbol_file, &symbols) || !length || length >= 32768)
        goto cleanup;
    wchar_t *leaf = wcsrchr(backend, L'\\');
    const wchar_t *root_leaf = wcsrchr(snapshots->root, L'\\');
    if (!leaf || !root_leaf || (size_t)(leaf - backend) + 32 >= 32768)
        goto cleanup;
    root_leaf++;
    for (size_t i = 0; i < 4; i++) {
        if (_swprintf_c(leaf + 1, 32768 - (size_t)(leaf + 1 - backend),
                        L"tcc\\lib\\%ls", names[i]) < 0 ||
            _swprintf_c(path, MAX_PATH, L"%ls\\%ls", snapshots->root, names[i]) < 0 ||
            _swprintf_c(argument, MAX_PATH, L"%ls\\%ls", root_leaf, names[i]) < 0 ||
            !(snapshots->runtime_paths[i] = copy_wide(path)) ||
            !(snapshots->runtime_arguments[i] = copy_wide(argument)))
            goto cleanup;
        FILE *input = _wfopen(backend, L"rb");
        if (!input)
            goto cleanup;
        HANDLE output = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                    NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (output == INVALID_HANDLE_VALUE) {
            fclose(input);
            goto cleanup;
        }
        snapshots->runtime_handles[i] = output;
        int copied = 1;
        if (!i || i == 3) {
            unsigned char buffer[8192];
            size_t count;
            while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
                if (!write_snapshot_bytes(output, buffer, count)) {
                    copied = 0;
                    break;
                }
        } else {
            char line[4096];
            int exports = 0;
            while (fgets(line, sizeof(line), input)) {
                size_t size = strlen(line);
                if (size == sizeof(line) - 1 && line[size - 1] != '\n') {
                    copied = 0;
                    break;
                }
                char *start = line;
                while (*start == ' ' || *start == '\t')
                    start++;
                char *end = start;
                while (*end && *end != ' ' && *end != '\t' && *end != '\r' && *end != '\n')
                    end++;
                char saved = *end;
                *end = 0;
                int omit = exports && matches_symbol(symbols, start);
                if (!strcmp(start, "EXPORTS"))
                    exports = 1;
                *end = saved;
                if (!omit && !write_snapshot_bytes(output, line, size)) {
                    copied = 0;
                    break;
                }
            }
            if (!exports)
                copied = 0;
        }
        if (ferror(input))
            copied = 0;
        if (fclose(input))
            copied = 0;
        if (!copied)
            goto cleanup;
    }
    if (!check_runtime_conflicts(snapshots->runtime_paths[0], symbols, 0) ||
        !check_runtime_conflicts(snapshots->runtime_paths[3], symbols, 1))
        goto cleanup;
    ok = 1;
cleanup:
    if (!ok)
        fputs("could not prepare bundled TCC runtime for native linking\n", stderr);
    native_free_symbols(symbols);
    return ok;
}

static int representable_dll_name(const wchar_t *name) {
    UINT codepage = GetACP();
    BOOL used_default = FALSE;
    DWORD flags = codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
    BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
    int bytes = WideCharToMultiByte(codepage, flags, name, -1, NULL, 0, NULL, used);
    if (!bytes || used_default)
        return 0;
    for (const wchar_t *p = name; *p; p++)
        if (*p < 32 || *p == L'"')
            return 0;
    return 1;
}

int vo4_snapshot_native_libraries(const wchar_t **libraries, size_t count,
                                  Vo4NativeSnapshots **result) {
    Vo4NativeSnapshots *snapshots = calloc(1, sizeof(*snapshots));
    LibraryIdentity *identities = NULL;
    wchar_t temp[MAX_PATH];
    DWORD length;
    int ok = 0;
    *result = NULL;
    if (!snapshots)
        goto cleanup;
    snapshots->paths = calloc(count ? count : 1, sizeof(*snapshots->paths));
    snapshots->arguments = calloc(count ? count : 1, sizeof(*snapshots->arguments));
    snapshots->items = calloc(count ? count : 1, sizeof(*snapshots->items));
    identities = calloc(count ? count : 1, sizeof(*identities));
    if (!snapshots->paths || !snapshots->arguments || !snapshots->items || !identities)
        goto cleanup;
    length = GetTempPathW(MAX_PATH, temp);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(temp, L"vnl", 0, snapshots->root))
        goto cleanup;
    if (!DeleteFileW(snapshots->root) || !CreateDirectoryW(snapshots->root, NULL))
        goto cleanup;
    snapshots->root_created = 1;
    snapshots->root_handle = CreateFileW(snapshots->root, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (snapshots->root_handle == INVALID_HANDLE_VALUE) {
        snapshots->root_handle = NULL;
        goto cleanup;
    }
    const wchar_t *root_leaf = wcsrchr(snapshots->root, L'\\');
    if (!root_leaf)
        goto cleanup;
    root_leaf++;
    for (size_t i = 0; i < count; i++) {
        HANDLE source = CreateFileW(libraries[i], GENERIC_READ, FILE_SHARE_READ, NULL,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (source == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "could not open native library %zu (Windows error %lu)\n", i + 1, GetLastError());
            goto cleanup;
        }
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(source, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            CloseHandle(source);
            fprintf(stderr, "could not inspect native library %zu\n", i + 1);
            goto cleanup;
        }
        LibraryIdentity identity = {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow,
                                    libraries[i]};
        int duplicate = 0;
        for (size_t j = 0; j < snapshots->count; j++)
            if (!wcscmp(identity.path, identities[j].path) ||
                ((identity.high || identity.low) && identity.volume == identities[j].volume &&
                 identity.high == identities[j].high && identity.low == identities[j].low))
                duplicate = 1;
        if (duplicate) {
            CloseHandle(source);
            continue;
        }
        unsigned char signature[2];
        DWORD read = 0;
        if (!ReadFile(source, signature, sizeof(signature), &read, NULL)) {
            CloseHandle(source);
            fprintf(stderr, "could not read native library %zu\n", i + 1);
            goto cleanup;
        }
        int dll = read == 2 && signature[0] == 'M' && signature[1] == 'Z';
        const wchar_t *name = wcsrchr(libraries[i], L'\\');
        const wchar_t *slash = wcsrchr(libraries[i], L'/');
        if (!name || (slash && slash > name))
            name = slash;
        name = name ? name + 1 : libraries[i];
        if (dll && (!*name || !representable_dll_name(name))) {
            CloseHandle(source);
            fputs("native DLL name cannot be represented for the bundled TCC backend\n", stderr);
            goto cleanup;
        }
        if (dll && !wcschr(name, L'.')) {
            CloseHandle(source);
            fputs("native DLL name must have a filename extension for the bundled TCC backend\n", stderr);
            goto cleanup;
        }
        if (dll) {
            for (size_t j = 0; j < snapshots->count; j++) {
                const wchar_t *other = wcsrchr(snapshots->paths[j], L'\\');
                if (snapshots->items[j].is_dll && other) {
                    int comparison = CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE,
                                                    other + 1, -1, name, -1);
                    if (!comparison || comparison == CSTR_EQUAL) {
                        CloseHandle(source);
                        fputs(comparison ? "distinct native libraries cannot use the same DLL name\n" :
                                          "could not compare native DLL names\n", stderr);
                        goto cleanup;
                    }
                }
            }
        }
        wchar_t directory[MAX_PATH], path[MAX_PATH], argument[MAX_PATH];
        size_t index = snapshots->count++;
        SnapshotItem *item = &snapshots->items[index];
        item->is_dll = dll;
        identities[index] = identity;
        if (_swprintf_c(directory, MAX_PATH, L"%ls\\d%zu", snapshots->root, index) < 0 ||
            _swprintf_c(path, MAX_PATH, L"%ls\\%ls", directory, dll ? name : L"library.a") < 0 ||
            _swprintf_c(argument, MAX_PATH, L"%ls\\d%zu\\%ls", root_leaf, index,
                        dll ? name : L"library.a") < 0 ||
            !(item->directory = copy_wide(directory)) ||
            !(snapshots->paths[index] = copy_wide(path)) ||
            !(snapshots->arguments[index] = copy_wide(argument))) {
            CloseHandle(source);
            goto cleanup;
        }
        if (!CreateDirectoryW(directory, NULL)) {
            CloseHandle(source);
            goto cleanup;
        }
        item->directory_created = 1;
        item->directory_handle = CreateFileW(directory, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                             NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (item->directory_handle == INVALID_HANDLE_VALUE) {
            item->directory_handle = NULL;
            CloseHandle(source);
            goto cleanup;
        }
        if (!CopyFileW(libraries[i], path, TRUE)) {
            CloseHandle(source);
            goto cleanup;
        }
        item->file_created = 1;
        CloseHandle(source);
        item->file_handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (item->file_handle == INVALID_HANDLE_VALUE) {
            item->file_handle = NULL;
            goto cleanup;
        }
    }
    *result = snapshots;
    snapshots = NULL;
    ok = 1;
cleanup:
    if (!ok)
        fputs("could not stage native libraries\n", stderr);
    free(identities);
    vo4_release_native_snapshots(snapshots);
    return ok;
}

int vo4_validate_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                  int require_providers, Vo4NativeSnapshots *snapshots) {
    NativeSymbol *symbols = NULL;
    LibraryIdentity *identities = NULL;
    size_t identity_count = 0;
    int ok = 0;
    if (!native_read_symbols(symbol_file, &symbols)) {
        fputs("could not read external declaration metadata\n", stderr);
        goto cleanup;
    }
    if (count) {
        identities = calloc(count, sizeof(*identities));
        if (!identities) {
            fputs("could not allocate native library metadata\n", stderr);
            goto cleanup;
        }
    }
    for (size_t i = 0; i < count; i++) {
        HANDLE file = CreateFileW(libraries[i], GENERIC_READ, FILE_SHARE_READ, NULL,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "could not open native library %zu (Windows error %lu)\n", i + 1, GetLastError());
            goto cleanup;
        }
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(file, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            CloseHandle(file);
            fprintf(stderr, "could not inspect native library %zu\n", i + 1);
            goto cleanup;
        }
        uint64_t length = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
        if (length > SIZE_MAX) {
            CloseHandle(file);
            fprintf(stderr, "native library %zu is too large to inspect\n", i + 1);
            goto cleanup;
        }
        LibraryIdentity identity = {info.dwVolumeSerialNumber, info.nFileIndexHigh, info.nFileIndexLow,
                                    libraries[i]};
        int duplicate = 0;
        for (size_t j = 0; j < identity_count; j++)
            if (!wcscmp(identity.path, identities[j].path) ||
                ((identity.high || identity.low) && identity.volume == identities[j].volume &&
                 identity.high == identities[j].high && identity.low == identities[j].low))
                duplicate = 1;
        if (duplicate) {
            CloseHandle(file);
            continue;
        }
        identities[identity_count++] = identity;
        size_t size = (size_t)length, offset = 0;
        unsigned char *data = malloc(size ? size : 1);
        if (!data) {
            CloseHandle(file);
            fputs("could not allocate native library data\n", stderr);
            goto cleanup;
        }
        while (offset < size) {
            DWORD chunk = size - offset > 1048576 ? 1048576 : (DWORD)(size - offset), read;
            if (!ReadFile(file, data + offset, chunk, &read, NULL) || read != chunk)
                break;
            offset += read;
        }
        CloseHandle(file);
        if (offset != size) {
            free(data);
            fprintf(stderr, "could not read native library %zu\n", i + 1);
            goto cleanup;
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            symbol->local_definitions = 0;
        int is_dll = size >= 2 && data[0] == 'M' && data[1] == 'Z';
        int valid = is_dll ? inspect_dll(data, size, symbols) : inspect_archive(data, size, symbols);
        free(data);
        if (!valid) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with Windows x64 TCC\n", i + 1);
            goto cleanup;
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions) {
                symbol->providers++;
                symbol->provider_is_dll = is_dll;
                symbol->provider_path = libraries[i];
            }
    }
    if (require_providers)
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
            if (!symbol->providers) {
                fprintf(stderr, "no explicitly supplied native library provides '%s'\n", symbol->name);
                goto cleanup;
            }
            if (symbol->providers > 1) {
                fprintf(stderr, "multiple explicitly supplied native libraries provide '%s'\n", symbol->name);
                goto cleanup;
            }
        }
    if (snapshots) {
        snapshots->symbols = symbols;
        symbols = NULL;
    }
    ok = 1;
cleanup:
    free(identities);
    native_free_symbols(symbols);
    return ok;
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

static int inspect_executable_imports(const unsigned char *data, size_t size, NativeSymbol *symbols) {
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

int vo4_verify_native_link(Vo4NativeSnapshots *snapshots, const wchar_t *executable) {
    FILE *file = _wfopen(executable, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length)
        ok = inspect_executable_imports(data, (size_t)length, snapshots->symbols);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify native symbol providers in linked executable\n", stderr);
    return ok;
}
