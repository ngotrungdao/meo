#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "native_library_internal.h"
#include "../../target/target.h"

static int validate_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                     int require_providers, Vo4NativeSnapshots *snapshots,
                                     const Vo4Target *target) {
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
        int locked_clang_snapshot = target == vo4_windows_clang_target() && snapshots &&
                                    snapshots->private_stage && i < snapshots->count &&
                                    !wcscmp(libraries[i], snapshots->paths[i]);
        DWORD share = FILE_SHARE_READ | (locked_clang_snapshot ? FILE_SHARE_WRITE : 0);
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
        Vo4NativeLibraryInfo library;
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

int vo4_validate_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                  int require_providers, Vo4NativeSnapshots *snapshots) {
    return validate_native_libraries(symbol_file, libraries, count, require_providers, snapshots,
                                     vo4_current_target());
}

int vo4_validate_clang_native_libraries(FILE *symbol_file, const wchar_t **libraries, size_t count,
                                        int require_providers, Vo4NativeSnapshots *snapshots) {
    return validate_native_libraries(symbol_file, libraries, count, require_providers, snapshots,
                                     vo4_windows_clang_target());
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

int vo4_verify_native_link(Vo4NativeSnapshots *snapshots, const wchar_t *executable) {
    const Vo4Target *target = vo4_current_target();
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
