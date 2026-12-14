#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "native_library_internal.h"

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
        int valid = is_dll ? native_inspect_dll(data, size, symbols) : native_inspect_archive(data, size, symbols);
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

int vo4_verify_native_link(Vo4NativeSnapshots *snapshots, const wchar_t *executable) {
    FILE *file = _wfopen(executable, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length)
        ok = native_inspect_executable_imports(data, (size_t)length, snapshots->symbols);
    if (file && fclose(file))
        ok = 0;
    free(data);
    if (!ok)
        fputs("could not verify native symbol providers in linked executable\n", stderr);
    return ok;
}
