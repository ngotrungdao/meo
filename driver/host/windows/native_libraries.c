#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#include "native_library_internal.h"
#include "../../native/pe-x64/native_pe.h"
#include "../../target/target.h"

static int validate_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                     int require_providers, MeoNativeSnapshots *snapshots,
                                     const MeoTarget *target) {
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
        int locked_snapshot = snapshots && snapshots->private_stage && i < snapshots->count &&
                              !wcscmp(libraries[i], snapshots->paths[i]);
        DWORD share = FILE_SHARE_READ | (locked_snapshot ? FILE_SHARE_WRITE : 0);
        HANDLE file = CreateFileW(libraries[i], GENERIC_READ, share, NULL,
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
        MeoNativeLibraryInfo library;
        int valid = target->inspect_library(data, size, symbols, &library);
        free(data);
        if (!valid) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with %s\n",
                    i + 1, target->description);
            goto cleanup;
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions) {
                symbol->providers++;
                symbol->provider_is_dll = library.dynamic;
                symbol->provider_context = libraries[i];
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

int meo_validate_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                  int require_providers, MeoNativeSnapshots *snapshots) {
    return validate_native_libraries(symbol_file, libraries, count, require_providers, snapshots,
                                     meo_current_target());
}

int meo_validate_clang_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                        int require_providers, MeoNativeSnapshots *snapshots) {
    return validate_native_libraries(symbol_file, libraries, count, require_providers, snapshots,
                                     meo_windows_clang_target());
}

static int archive_has_elf_members(HANDLE file, uint64_t file_size) {
    unsigned char header[68];
    DWORD read;
    if (file_size < 8 || !ReadFile(file, header, 8, &read, NULL) || read != 8 ||
        memcmp(header, "!<arch>\n", 8))
        return 0;
    uint64_t offset = 8;
    while (offset < file_size) {
        if (file_size - offset < 60 ||
            !ReadFile(file, header, 60, &read, NULL) || read != 60 ||
            header[58] != '`' || header[59] != '\n')
            return 0;
        uint64_t member_size = 0;
        size_t begin = 48, end = 58;
        while (begin < end && header[begin] == ' ')
            ++begin;
        while (end > begin && header[end - 1] == ' ')
            --end;
        if (begin == end)
            return 0;
        for (size_t i = begin; i < end; ++i) {
            if (header[i] < '0' || header[i] > '9' ||
                member_size > (UINT64_MAX - (unsigned)(header[i] - '0')) / 10)
                return 0;
            member_size = member_size * 10 + (unsigned)(header[i] - '0');
        }
        uint64_t data_offset = offset + 60;
        if (member_size > file_size - data_offset)
            return 0;
        char name[17];
        memcpy(name, header, 16);
        name[16] = 0;
        for (size_t i = 16; i && name[i - 1] == ' '; --i)
            name[i - 1] = 0;
        size_t skip = 0;
        if (!strcmp(name, "/") || !strcmp(name, "//")) {
            skip = (size_t)member_size;
        } else if (!strncmp(name, "#1/", 3)) {
            char *tail;
            unsigned long name_size = strtoul(name + 3, &tail, 10);
            if (!name[3] || *tail || name_size > member_size)
                return 0;
            skip = (size_t)name_size;
        }
        if (skip < member_size) {
            unsigned char magic[4];
            LARGE_INTEGER position;
            position.QuadPart = (LONGLONG)(data_offset + skip);
            if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN) ||
                !ReadFile(file, magic, sizeof(magic), &read, NULL) || read != sizeof(magic))
                return 0;
            return !memcmp(magic, "\x7f" "ELF", 4);
        }
        offset = data_offset + member_size + (member_size & 1);
        if (offset > file_size)
            return 0;
        LARGE_INTEGER position;
        position.QuadPart = (LONGLONG)offset;
        if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN))
            return 0;
    }
    return 0;
}

int meo_clang_native_snapshots_supported(MeoNativeSnapshots *snapshots) {
    if (!snapshots)
        return 0;
    for (size_t i = 0; i < snapshots->count; ++i) {
        if (snapshots->items[i].is_dll)
            continue;
        HANDLE file = CreateFileW(snapshots->paths[i], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "could not inspect staged native library %zu (Windows error %lu)\n",
                    i + 1, GetLastError());
            return -1;
        }
        LARGE_INTEGER size;
        int legacy_elf = GetFileSizeEx(file, &size) && size.QuadPart >= 0 &&
                         archive_has_elf_members(file, (uint64_t)size.QuadPart);
        if (!CloseHandle(file)) {
            fputs("could not close staged native library during backend selection\n", stderr);
            return -1;
        }
        if (legacy_elf)
            return 0;
    }
    return 1;
}

static int matches_provider_name(const NativeSymbol *symbol, const char *name) {
    const wchar_t *path = symbol->provider_context;
    if (!path)
        return 0;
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

int meo_verify_clang_native_image(MeoNativeSnapshots *snapshots, const unsigned char *data, size_t size) {
    if (!snapshots || !snapshots->private_stage || !snapshots->clang_arguments || !data ||
        (snapshots->clang_symbol_count && !snapshots->clang_symbols)) {
        fputs("could not prepare Clang native provider verification\n", stderr);
        return 0;
    }
    for (NativeSymbol *symbol = snapshots->symbols; symbol; symbol = symbol->next)
        symbol->linked_import = 0;
    int ok = native_inspect_executable_imports(data, size, snapshots->symbols, matches_provider_name) &&
             (!snapshots->clang_symbol_count ||
              native_verify_pe_provider_witness(data, size, snapshots->clang_marker, snapshots->clang_symbols,
                                                 matches_provider_name));
    if (!ok)
        fputs("could not verify Clang native symbol providers in linked output\n", stderr);
    return ok;
}

int meo_verify_native_link(MeoNativeSnapshots *snapshots, const wchar_t *executable) {
    const MeoTarget *target = meo_current_target();
    FILE *file = _wfopen(executable, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length)
        ok = target->inspect_executable_imports &&
             target->inspect_executable_imports(data, (size_t)length, snapshots->symbols,
                                                matches_provider_name);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify native symbol providers in linked executable\n", stderr);
    return ok;
}
