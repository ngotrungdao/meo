#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "native_library_internal.h"
#include "wide_format.h"
#include "../../target/target.h"
#include "../../native/pe-x64/native_pe.h"

static wchar_t *copy_wide(const wchar_t *text) {
    size_t length = wcslen(text) + 1;
    wchar_t *copy = malloc(length * sizeof(*copy));
    if (copy)
        memcpy(copy, text, length * sizeof(*copy));
    return copy;
}

int vo4_release_native_snapshots(Vo4NativeSnapshots *snapshots) {
    if (!snapshots)
        return 1;
    int ok = 1;
    for (size_t i = 0; i < VO4_WINDOWS_RUNTIME_COUNT; i++) {
        if (snapshots->runtime_handles[i] && !CloseHandle(snapshots->runtime_handles[i])) {
            fputs("could not close staged TCC runtime file\n", stderr);
            ok = 0;
        }
        if (snapshots->runtime_handles[i] && !DeleteFileW(snapshots->runtime_paths[i])) {
            fprintf(stderr, "could not remove staged TCC runtime file (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        free(snapshots->runtime_paths[i]);
        free(snapshots->runtime_arguments[i]);
    }
    for (size_t i = 0; i < snapshots->count; i++) {
        SnapshotItem *item = &snapshots->items[i];
        if (item->witness_handle && !CloseHandle(item->witness_handle)) {
            fputs("could not close staged witness archive\n", stderr);
            ok = 0;
        }
        if (item->witness_created && !DeleteFileW(item->witness_path)) {
            fprintf(stderr, "could not remove staged witness archive (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        if (item->file_handle && !CloseHandle(item->file_handle)) {
            fputs("could not close staged native library\n", stderr);
            ok = 0;
        }
        if (item->file_created && !DeleteFileW(snapshots->paths[i])) {
            fprintf(stderr, "could not remove staged native library (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        if (item->directory_handle && !CloseHandle(item->directory_handle)) {
            fputs("could not close native staging directory\n", stderr);
            ok = 0;
        }
        if (item->directory_created && !RemoveDirectoryW(item->directory)) {
            fprintf(stderr, "could not remove native staging directory (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        free(snapshots->paths[i]);
        free(snapshots->arguments[i]);
        free(item->directory);
        free(item->witness_path);
        free(item->witness_argument);
    }
    if (snapshots->root_handle && !CloseHandle(snapshots->root_handle)) {
        fputs("could not close native staging root\n", stderr);
        ok = 0;
    }
    if (snapshots->root_created && !RemoveDirectoryW(snapshots->root)) {
        fprintf(stderr, "could not remove native staging root (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    if (!vo4_clang_stage_release(snapshots->private_stage))
        ok = 0;
    free(snapshots->paths);
    free(snapshots->arguments);
    free(snapshots->items);
    free(snapshots->clang_arguments);
    free(snapshots->clang_symbols);
    native_free_symbols(snapshots->symbols);
    free(snapshots);
    return ok;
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

int vo4_check_native_library_names(Vo4NativeSnapshots *snapshots, const wchar_t *output) {
    const wchar_t *name = wcsrchr(output, L'\\');
    if (!name)
        return 0;
    ++name;
    for (size_t i = 0; i < snapshots->count; ++i) {
        if (!snapshots->items[i].is_dll)
            continue;
        const wchar_t *other = wcsrchr(snapshots->paths[i], L'\\');
        int comparison = other ? CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE,
                                                other + 1, -1, name, -1) : 0;
        if (!comparison || comparison == CSTR_EQUAL) {
            fputs("native DLL name conflicts with the output library or could not be compared\n", stderr);
            return 0;
        }
    }
    return 1;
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

static int rename_snapshot_dll(HANDLE file, const wchar_t *name) {
    UINT codepage = GetACP();
    BOOL used_default = FALSE;
    BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
    DWORD flags = codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
    int encoded_size = WideCharToMultiByte(codepage, flags, name, -1, NULL, 0, NULL, used);
    if (!encoded_size || used_default)
        return 0;
    char *encoded = malloc((size_t)encoded_size);
    if (!encoded)
        return 0;
    if (!WideCharToMultiByte(codepage, flags, name, -1, encoded, encoded_size, NULL, used) ||
        used_default) {
        free(encoded);
        return 0;
    }
    LARGE_INTEGER length, position;
    if (!GetFileSizeEx(file, &length) || length.QuadPart < 0 ||
        (uint64_t)length.QuadPart > SIZE_MAX) {
        free(encoded);
        return 0;
    }
    size_t size = (size_t)length.QuadPart, offset = 0;
    unsigned char *data = malloc(size ? size : 1);
    if (!data) {
        free(encoded);
        return 0;
    }
    position.QuadPart = 0;
    int ok = SetFilePointerEx(file, position, NULL, FILE_BEGIN) != 0;
    while (ok && offset < size) {
        DWORD chunk = size - offset > 1048576 ? 1048576 : (DWORD)(size - offset), read;
        if (!ReadFile(file, data + offset, chunk, &read, NULL) || read != chunk)
            ok = 0;
        else
            offset += read;
    }
    if (ok)
        ok = native_rename_dll(&data, &size, encoded);
    position.QuadPart = 0;
    if (ok)
        ok = SetFilePointerEx(file, position, NULL, FILE_BEGIN) && write_snapshot_bytes(file, data, size) &&
             SetEndOfFile(file) && FlushFileBuffers(file);
    free(data);
    free(encoded);
    return ok;
}

static int read_clang_snapshot(const wchar_t *path, unsigned char **result, size_t *result_size) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    unsigned char *data = NULL;
    size_t size = 0, offset = 0;
    int ok = 0;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        goto cleanup;
    uint64_t length = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
    if (length > SIZE_MAX)
        goto cleanup;
    size = (size_t)length;
    data = malloc(size ? size : 1);
    if (!data)
        goto cleanup;
    while (offset < size) {
        DWORD chunk = size - offset > 1048576 ? 1048576 : (DWORD)(size - offset), read;
        if (!ReadFile(file, data + offset, chunk, &read, NULL) || read != chunk)
            goto cleanup;
        offset += read;
    }
    ok = 1;
cleanup:
    if (!CloseHandle(file))
        ok = 0;
    if (ok) {
        *result = data;
        *result_size = size;
    } else {
        free(data);
    }
    return ok;
}

static int clang_dll_witness_names_available(const unsigned char *data, size_t size,
                                             const char *prefix, size_t count) {
    NativeSymbol *symbols = NULL;
    char (*names)[128] = NULL;
    int ok = 0;
    if (count > SIZE_MAX / sizeof(*symbols) || count > SIZE_MAX / sizeof(*names))
        return 0;
    symbols = calloc(count, sizeof(*symbols));
    names = calloc(count, sizeof(*names));
    if (!symbols || !names)
        goto cleanup;
    for (size_t i = 0; i < count; ++i) {
        int length = snprintf(names[i], sizeof(names[i]), "%s%zu", prefix, i);
        if (length < 0 || (size_t)length >= sizeof(names[i]))
            goto cleanup;
        symbols[i].name = names[i];
        symbols[i].next = i + 1 < count ? &symbols[i + 1] : NULL;
    }
    if (!native_inspect_dll(data, size, symbols))
        goto cleanup;
    for (size_t i = 0; i < count; ++i)
        if (symbols[i].local_definitions)
            goto cleanup;
    ok = 1;
cleanup:
    free(names);
    free(symbols);
    return ok;
}

int vo4_prepare_clang_witness_snapshots(Vo4NativeSnapshots *snapshots, const char *prefix,
                                        const unsigned char marker[32]) {
    NativeSymbol *subset = NULL;
    size_t *indices = NULL;
    unsigned char *data = NULL, *marked = NULL;
    size_t data_size = 0, marked_size = 0, count = 0;
    int ok = 0;
    if (!snapshots || !prefix || !marker || snapshots->clang_arguments)
        return 0;
    memcpy(snapshots->clang_marker, marker, sizeof(snapshots->clang_marker));
    for (NativeSymbol *symbol = snapshots->symbols; symbol; symbol = symbol->next) {
        if (!symbol->called)
            continue;
        if (!symbol->name || !symbol->provider_context)
            goto cleanup;
        NativeSymbol *prior;
        for (prior = snapshots->symbols; prior != symbol; prior = prior->next)
            if (prior->called && !strcmp(prior->name, symbol->name))
                break;
        if (prior != symbol) {
            if (prior->provider_is_dll != symbol->provider_is_dll ||
                wcscmp(prior->provider_context, symbol->provider_context))
                goto cleanup;
            continue;
        }
        if (count == SIZE_MAX / sizeof(NativeSymbol))
            goto cleanup;
        ++count;
    }
    if (snapshots->count > SIZE_MAX / sizeof(*snapshots->clang_arguments) ||
        count > SIZE_MAX / sizeof(*indices))
        goto cleanup;
    snapshots->clang_arguments = calloc(snapshots->count ? snapshots->count : 1,
                                       sizeof(*snapshots->clang_arguments));
    snapshots->clang_symbols = calloc(count ? count : 1, sizeof(*snapshots->clang_symbols));
    subset = calloc(count ? count : 1, sizeof(*subset));
    indices = calloc(count ? count : 1, sizeof(*indices));
    if (!snapshots->clang_arguments || !snapshots->clang_symbols || !subset || !indices)
        goto cleanup;
    size_t n = 0;
    for (NativeSymbol *symbol = snapshots->symbols; symbol; symbol = symbol->next) {
        if (!symbol->called)
            continue;
        int duplicate = 0;
        for (NativeSymbol *prior = snapshots->symbols; prior != symbol; prior = prior->next)
            if (prior->called && !strcmp(prior->name, symbol->name)) {
                duplicate = 1;
                break;
            }
        if (duplicate)
            continue;
        snapshots->clang_symbols[n].name = symbol->name;
        snapshots->clang_symbols[n].provider_is_dll = symbol->provider_is_dll;
        snapshots->clang_symbols[n].provider_context = symbol->provider_context;
        snapshots->clang_symbols[n].next = n + 1 < count ? &snapshots->clang_symbols[n + 1] : NULL;
        ++n;
    }
    snapshots->clang_symbol_count = count;
    const wchar_t *root_leaf = wcsrchr(snapshots->root, L'\\');
    if (!root_leaf)
        goto cleanup;
    ++root_leaf;
    for (size_t i = 0; i < snapshots->count; ++i) {
        SnapshotItem *item = &snapshots->items[i];
        if (!count) {
            snapshots->clang_arguments[i] = snapshots->arguments[i];
            continue;
        }
        if (!read_clang_snapshot(snapshots->paths[i], &data, &data_size))
            goto cleanup;
        if (item->is_dll) {
            if (!clang_dll_witness_names_available(data, data_size, prefix, count))
                goto cleanup;
            snapshots->clang_arguments[i] = snapshots->arguments[i];
            free(data);
            data = NULL;
            continue;
        }
        size_t selected = 0;
        for (size_t j = 0; j < count; ++j) {
            const wchar_t *provider = snapshots->clang_symbols[j].provider_context;
            if (wcscmp(provider, snapshots->paths[i]))
                continue;
            subset[selected] = (NativeSymbol){0};
            subset[selected].name = snapshots->clang_symbols[j].name;
            if (selected)
                subset[selected - 1].next = &subset[selected];
            indices[selected++] = j;
        }
        if (!native_mark_coff_witness_archive(data, data_size, selected ? subset : NULL, prefix,
                                               selected ? indices : NULL, count,
                                               native_inspect_coff_archive_member,
                                               native_mark_coff_witness_object,
                                               native_coff_witness_names_available, &marked, &marked_size))
            goto cleanup;
        free(data);
        data = NULL;
        wchar_t path[32768], argument[32768];
        if (vo4_wide_format(path, 32768, L"%ls\\witness.a", item->directory) < 0 ||
            (snapshots->private_stage ?
             vo4_wide_format(argument, 32768, L"%ls", path) :
             vo4_wide_format(argument, 32768, L"%ls\\d%zu\\witness.a", root_leaf, i)) < 0 ||
            !(item->witness_path = copy_wide(path)) ||
            !(item->witness_argument = copy_wide(argument)))
            goto cleanup;
        HANDLE output = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                    NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (output == INVALID_HANDLE_VALUE)
            goto cleanup;
        item->witness_handle = output;
        item->witness_created = 1;
        if (!write_snapshot_bytes(output, marked, marked_size) || !FlushFileBuffers(output))
            goto cleanup;
        snapshots->clang_arguments[i] = item->witness_argument;
        free(marked);
        marked = NULL;
    }
    for (size_t j = 0; j < count; ++j) {
        size_t matches = 0;
        for (size_t i = 0; i < snapshots->count; ++i)
            if (snapshots->items[i].is_dll == snapshots->clang_symbols[j].provider_is_dll &&
                !wcscmp(snapshots->clang_symbols[j].provider_context, snapshots->paths[i]))
                ++matches;
        if (matches != 1)
            goto cleanup;
    }
    ok = 1;
cleanup:
    free(data);
    free(marked);
    free(indices);
    free(subset);
    if (!ok)
        fputs("could not prepare Clang native provider witnesses\n", stderr);
    return ok;
}

const wchar_t **vo4_clang_snapshot_arguments(Vo4NativeSnapshots *snapshots) {
    return snapshots ? (const wchar_t **)snapshots->clang_arguments : NULL;
}

NativeSymbol *vo4_clang_snapshot_symbols(Vo4NativeSnapshots *snapshots, size_t *count) {
    if (!snapshots || !count)
        return NULL;
    *count = snapshots->clang_symbol_count;
    return snapshots->clang_symbols;
}

static int check_runtime_conflicts(const wchar_t *path, NativeSymbol *symbols, int archive) {
    FILE *file = _wfopen(path, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, file) == (size_t)length &&
        (archive ? vo4_current_target()->inspect_runtime_archive(data, (size_t)length, symbols) :
                   vo4_current_target()->inspect_object(data, (size_t)length, symbols, VO4_OBJECT_RUNTIME))) {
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

int vo4_prepare_native_runtime(Vo4NativeSnapshots *snapshots, FILE *symbol_file, int library) {
    NativeSymbol *symbols = NULL;
    wchar_t backend[32768], path[MAX_PATH], argument[MAX_PATH];
    int ok = 0;
    if (!native_read_symbols(symbol_file, &symbols))
        goto cleanup;
    const wchar_t *root_leaf = wcsrchr(snapshots->root, L'\\');
    if (!root_leaf)
        goto cleanup;
    root_leaf++;
    for (size_t i = 0; i < VO4_WINDOWS_RUNTIME_COUNT; i++) {
        if (i == VO4_WINDOWS_RUNTIME_DLLCRT1 && !library)
            continue;
        const wchar_t *name = vo4_windows_runtime_name((Vo4WindowsRuntimeFile)i);
        if (!name || !vo4_windows_runtime_path(backend, 32768, (Vo4WindowsRuntimeFile)i) ||
            vo4_wide_format(path, MAX_PATH, L"%ls\\%ls", snapshots->root, name) < 0 ||
            vo4_wide_format(argument, MAX_PATH, L"%ls\\%ls", root_leaf, name) < 0 ||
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
        if (i == VO4_WINDOWS_RUNTIME_CRT1 || i == VO4_WINDOWS_RUNTIME_LIBTCC1 ||
            i == VO4_WINDOWS_RUNTIME_DLLCRT1) {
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
                int omit = exports && native_matches_symbol(symbols, start);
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
    if (!check_runtime_conflicts(snapshots->runtime_paths[VO4_WINDOWS_RUNTIME_CRT1], symbols, 0) ||
        !check_runtime_conflicts(snapshots->runtime_paths[VO4_WINDOWS_RUNTIME_LIBTCC1], symbols, 1) ||
        (library && !check_runtime_conflicts(snapshots->runtime_paths[VO4_WINDOWS_RUNTIME_DLLCRT1], symbols, 0)))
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

static int snapshot_native_libraries(const wchar_t **libraries, size_t count,
                                     Vo4NativeSnapshots **result, int clang) {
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
    if (clang) {
        if (!vo4_clang_stage_create(&snapshots->private_stage) ||
            vo4_wide_format(snapshots->root, 32768, L"%ls",
                            vo4_clang_stage_path(snapshots->private_stage)) < 0)
            goto cleanup;
    } else {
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
    }
    const wchar_t *root_leaf = wcsrchr(snapshots->root, L'\\');
    if (!root_leaf)
        goto cleanup;
    root_leaf++;
    for (size_t i = 0; i < count; i++) {
        HANDLE source = CreateFileW(libraries[i], GENERIC_READ, FILE_SHARE_READ, NULL,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (source == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "could not open native library %zu for snapshot (Windows error %lu)\n",
                    i + 1, GetLastError());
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
        wchar_t directory[32768], path[32768], argument[32768];
        size_t index = snapshots->count++;
        SnapshotItem *item = &snapshots->items[index];
        item->is_dll = dll;
        identities[index] = identity;
        if (vo4_wide_format(directory, 32768, L"%ls\\d%zu", snapshots->root, index) < 0 ||
            vo4_wide_format(path, 32768, L"%ls\\%ls", directory, dll ? name : L"library.a") < 0 ||
            (clang ? vo4_wide_format(argument, 32768, L"%ls", path) :
             vo4_wide_format(argument, 32768, L"%ls\\d%zu\\%ls", root_leaf, index,
                             dll ? name : L"library.a")) < 0 ||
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
        if (clang) {
            HANDLE output = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                        NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (output == INVALID_HANDLE_VALUE) {
                CloseHandle(source);
                goto cleanup;
            }
            item->file_handle = output;
            item->file_created = 1;
            LARGE_INTEGER position;
            position.QuadPart = 0;
            int copied = SetFilePointerEx(source, position, NULL, FILE_BEGIN) != 0;
            unsigned char buffer[8192];
            DWORD copied_bytes;
            while (copied) {
                if (!ReadFile(source, buffer, sizeof(buffer), &copied_bytes, NULL)) {
                    copied = 0;
                    break;
                }
                if (!copied_bytes)
                    break;
                copied = write_snapshot_bytes(output, buffer, copied_bytes);
            }
            if (copied && dll && !rename_snapshot_dll(output, name)) {
                fputs("could not update staged DLL identity\n", stderr);
                copied = 0;
            }
            if (!CloseHandle(source) || !FlushFileBuffers(output))
                copied = 0;
            if (!copied)
                goto cleanup;
        } else {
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

int vo4_snapshot_native_libraries(const wchar_t **libraries, size_t count,
                                  Vo4NativeSnapshots **result) {
    return snapshot_native_libraries(libraries, count, result, 0);
}

int vo4_snapshot_clang_native_libraries(const wchar_t **libraries, size_t count,
                                        Vo4NativeSnapshots **result) {
    return snapshot_native_libraries(libraries, count, result, 1);
}

