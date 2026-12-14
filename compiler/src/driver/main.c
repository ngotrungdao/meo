#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "compiler.h"
#include "native_headers.h"
#include "native_libraries.h"
#include "package_build.h"

static int has_extension(const wchar_t *path, const wchar_t *extension) {
    size_t length = wcslen(path), suffix = wcslen(extension);
    return length > suffix && wcscmp(path + length - suffix, extension) == 0;
}

static wchar_t *with_extension(const wchar_t *path, const wchar_t *extension) {
    size_t base = wcslen(path) - 4;
    wchar_t *result = malloc((base + wcslen(extension) + 1) * sizeof(*result));
    if (result) {
        memcpy(result, path, base * sizeof(*result));
        wcscpy(result + base, extension);
    }
    return result;
}

static char *read_source(const wchar_t *path) {
    FILE *file = _wfopen(path, L"rb");
    char *source = NULL;
    long length;
    if (!file)
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 && !fseek(file, 0, SEEK_SET)) {
        source = malloc((size_t)length + 1);
        if (source) {
            if (fread(source, 1, (size_t)length, file) != (size_t)length ||
                memchr(source, 0, (size_t)length)) {
                free(source);
                source = NULL;
            } else {
                source[length] = 0;
            }
        }
    }
    fclose(file);
    return source;
}

static int save_c(FILE *generated, const wchar_t *path) {
    char bytes[8192];
    size_t count;
    int ok = 1;
    FILE *file = _wfopen(path, L"wb");
    if (!file)
        return 0;
    rewind(generated);
    while ((count = fread(bytes, 1, sizeof(bytes), generated)) != 0) {
        if (fwrite(bytes, 1, count, file) != count) {
            ok = 0;
            break;
        }
    }
    if (ferror(generated))
        ok = 0;
    if (fclose(file))
        ok = 0;
    return ok;
}

static int build_executable_with_native(const wchar_t *c_path, const wchar_t *exe_path,
                                        Vo4NativeSnapshots *snapshots) {
    static wchar_t backend[32768];
    static wchar_t command[32768];
    wchar_t directory[MAX_PATH], input[MAX_PATH], binary[MAX_PATH], replacement[MAX_PATH] = L"";
    wchar_t destination[32768];
    const wchar_t *input_leaf, *binary_leaf;
    wchar_t *leaf;
    DWORD length = GetModuleFileNameW(NULL, backend, sizeof(backend) / sizeof(*backend));
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child;
    DWORD status = 1;
    int ok = 0;
    if (!length || length >= sizeof(backend) / sizeof(*backend))
        return 0;
    leaf = wcsrchr(backend, L'\\');
    if (!leaf || (size_t)(leaf - backend) + 13 >= sizeof(backend) / sizeof(*backend))
        return 0;
    wcscpy(leaf + 1, L"tcc\\tcc.exe");
    length = GetTempPathW(MAX_PATH, directory);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(directory, L"voc", 0, input))
        return 0;
    if (!GetTempFileNameW(directory, L"vox", 0, binary)) {
        DeleteFileW(input);
        return 0;
    }
    input_leaf = wcsrchr(input, L'\\') + 1;
    binary_leaf = wcsrchr(binary, L'\\') + 1;
    if (!CopyFileW(c_path, input, FALSE))
        goto cleanup;
    int used = _swprintf_c(command, sizeof(command) / sizeof(*command),
                           L"\"%ls\" -std=c99 -Wl,--dynamicbase %ls-o \"%ls\" -x c \"%ls\"",
                           backend, snapshots ? L"-nostdlib " : L"", binary_leaf, input_leaf);
    if (used < 0)
        goto command_too_long;
    if (snapshots) {
        const wchar_t **arguments = vo4_snapshot_arguments(snapshots);
        const wchar_t **runtime = vo4_native_runtime_arguments(snapshots);
        int added = _swprintf_c(command + used, 32768 - (size_t)used, L" -x none");
        if (added < 0)
            goto command_too_long;
        used += added;
        for (size_t i = 0; i < vo4_snapshot_count(snapshots); i++) {
            added = _swprintf_c(command + used, 32768 - (size_t)used, L" \"%ls\"", arguments[i]);
            if (added < 0)
                goto command_too_long;
            used += added;
        }
        added = _swprintf_c(command + used, 32768 - (size_t)used,
                            L" \"%ls\" \"%ls\" \"%ls\" \"%ls\"",
                            runtime[0], runtime[3], runtime[1], runtime[2]);
        if (added < 0)
            goto command_too_long;
    }
    startup.cb = sizeof(startup);
    if (!CreateProcessW(backend, command, NULL, NULL, FALSE, 0, NULL, directory, &startup, &child)) {
        fprintf(stderr, "could not start bundled TCC (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (status != 0 || (snapshots && !vo4_verify_native_link(snapshots, binary)))
        goto cleanup;
    length = GetFullPathNameW(exe_path, 32768, destination, NULL);
    if (!length || length >= 32768 || !(leaf = wcsrchr(destination, L'\\')))
        goto cleanup;
    if (leaf == destination + 2 && destination[1] == L':')
        leaf[1] = 0;
    else
        *leaf = 0;
    if (!GetTempFileNameW(destination, L"vob", 0, replacement) ||
        !CopyFileW(binary, replacement, FALSE) ||
        !MoveFileExW(replacement, exe_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fprintf(stderr, "could not save executable (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
command_too_long:
    fputs("native linker command exceeds the Windows command-line limit\n", stderr);
cleanup:
    DeleteFileW(input);
    DeleteFileW(binary);
    if (*replacement)
        DeleteFileW(replacement);
    return ok;
}

static char *utf8_path(const wchar_t *path) {
    int length = WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
    char *result = length ? malloc((size_t)length) : NULL;
    if (result && !WideCharToMultiByte(CP_UTF8, 0, path, -1, result, length, NULL, NULL)) {
        free(result);
        return NULL;
    }
    return result;
}

typedef struct LoadedModule {
    Vo4Source *files;
    size_t count;
    struct LoadedModule *next;
} LoadedModule;

typedef struct ProjectSources {
    wchar_t root[32768];
    LoadedModule *loaded;
} ProjectSources;

static int compare_source_paths(const void *left, const void *right) {
    return strcmp(((const Vo4Source *)left)->path, ((const Vo4Source *)right)->path);
}

static int load_project_module(void *context, const char *name, const Vo4Source **result, size_t *count) {
    ProjectSources *project = context;
    wchar_t directory[32768], path[32768];
    int root_size = (int)wcslen(project->root);
    if (root_size + 2 >= 32768)
        return 0;
    wcscpy(directory, project->root);
    directory[root_size++] = L'\\';
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, directory + root_size,
                             32768 - root_size))
        return 0;
    size_t directory_size = wcslen(directory);
    if (directory_size + 7 >= 32768)
        return 0;
    wcscpy(path, directory);
    wcscat(path, L"\\*.vo4");
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(path, &entry);
    if (search == INVALID_HANDLE_VALUE)
        return 0;
    LoadedModule *batch = calloc(1, sizeof(*batch));
    if (!batch) {
        FindClose(search);
        return 0;
    }
    batch->next = project->loaded;
    project->loaded = batch;
    size_t capacity = 0;
    int ok = 1;
    do {
        if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !has_extension(entry.cFileName, L".vo4"))
            continue;
        if (batch->count == capacity) {
            if (capacity > SIZE_MAX / sizeof(*batch->files) / 2) {
                ok = 0;
                break;
            }
            capacity = capacity ? capacity * 2 : 8;
            Vo4Source *grown = realloc(batch->files, capacity * sizeof(*grown));
            if (!grown) {
                ok = 0;
                break;
            }
            batch->files = grown;
        }
        if (directory_size + wcslen(entry.cFileName) + 2 > 32768) {
            ok = 0;
            break;
        }
        wcscpy(path, directory);
        wcscat(path, L"\\");
        wcscat(path, entry.cFileName);
        Vo4Source *source = &batch->files[batch->count++];
        source->path = utf8_path(path);
        source->text = read_source(path);
        if (!source->path || !source->text) {
            ok = 0;
            break;
        }
    } while (FindNextFileW(search, &entry));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = 0;
    FindClose(search);
    if (!ok || !batch->count)
        return 0;
    qsort(batch->files, batch->count, sizeof(*batch->files), compare_source_paths);
    *result = batch->files;
    *count = batch->count;
    return 1;
}

static void release_sources(Vo4Source *sources, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free((void *)sources[i].text);
        free((void *)sources[i].path);
    }
    free(sources);
}

typedef struct NativeValidation {
    const wchar_t *generated;
    const wchar_t **headers;
    size_t header_count;
    const wchar_t **libraries;
    size_t library_count;
    int emit_only;
    Vo4NativeSnapshots *snapshots;
} NativeValidation;

static int validate_native_output(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    NativeValidation *native = context;
    int has_native;
    (void)generated;
    if (!vo4_validate_native_headers(declarations, symbols, native->generated,
                                     native->headers, native->header_count, &has_native))
        return 0;
    const wchar_t **libraries = native->libraries;
    size_t library_count = native->library_count;
    if (!native->emit_only && library_count) {
        if (!vo4_snapshot_native_libraries(libraries, library_count, &native->snapshots))
            return 0;
        libraries = vo4_snapshot_paths(native->snapshots);
        library_count = vo4_snapshot_count(native->snapshots);
    }
    if (!vo4_validate_native_libraries(symbols, libraries, library_count,
                                       has_native && (!native->emit_only || native->library_count),
                                       native->snapshots))
        return 0;
    if (native->snapshots && !vo4_prepare_native_runtime(native->snapshots, symbols))
        return 0;
    return 1;
}

static int build_native_package(const wchar_t *c_path, const wchar_t *exe_path,
                                FILE *declarations, FILE *symbols,
                                const wchar_t **headers, size_t header_count,
                                const wchar_t **libraries, size_t library_count) {
    NativeValidation native = {c_path, headers, header_count, libraries, library_count, 0, NULL};
    int ok = validate_native_output(&native, NULL, declarations, symbols);
    if (ok && !build_executable_with_native(c_path, exe_path, native.snapshots)) {
        fputs("backend failed to build package\n", stderr);
        ok = 0;
    }
    vo4_release_native_snapshots(native.snapshots);
    return ok;
}

static int compile_file(int argc, wchar_t **argv) {
    int emit_only = 0;
    unsigned disabled_features = 0;
    int status = 1;
    int source_count = 0, header_count = 0, library_count = 0;
    wchar_t *c_path = NULL, *exe_path = NULL;
    const wchar_t *destination = NULL;
    const wchar_t **inputs = NULL, **headers = NULL, **libraries = NULL;
    Vo4Source *sources = NULL;
    ProjectSources project = {0};
    wchar_t full_path[32768];
    wchar_t temp_directory[MAX_PATH], temp_path[MAX_PATH] = L"";
    wchar_t declaration_path[MAX_PATH] = L"", symbol_path[MAX_PATH] = L"";
    FILE *generated = NULL, *declarations = NULL, *symbols = NULL;
    inputs = calloc((size_t)argc, sizeof(*inputs));
    headers = calloc((size_t)argc, sizeof(*headers));
    libraries = calloc((size_t)argc, sizeof(*libraries));
    if (!inputs || !headers || !libraries) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; i++) {
        if (!wcscmp(argv[i], L"--emit-c") && !emit_only) {
            emit_only = 1;
        } else if (!wcscmp(argv[i], L"--no-weak-sets") && !(disabled_features & VO4_DISABLE_WEAK_SETS)) {
            disabled_features |= VO4_DISABLE_WEAK_SETS;
        } else if (!wcscmp(argv[i], L"--no-weak-map-keys") && !(disabled_features & VO4_DISABLE_WEAK_MAP_KEYS)) {
            disabled_features |= VO4_DISABLE_WEAK_MAP_KEYS;
        } else if (!wcscmp(argv[i], L"--c-header") && i + 1 < argc && argv[i + 1][0] != L'-') {
            headers[header_count++] = argv[++i];
        } else if (!wcscmp(argv[i], L"--native-lib") && i + 1 < argc && argv[i + 1][0] != L'-') {
            libraries[library_count++] = argv[++i];
        } else if (argv[i][0] == L'-') {
            goto usage;
        } else {
            inputs[source_count++] = argv[i];
        }
    }
    if (emit_only && source_count > 1 && has_extension(inputs[source_count - 1], L".c"))
        destination = inputs[--source_count];
    if (!source_count)
        goto usage;
    for (int i = 0; i < source_count; ++i)
        if (!has_extension(inputs[i], L".vo4"))
            goto usage;
    sources = calloc((size_t)source_count, sizeof(*sources));
    if (!sources) {
        fputs("could not allocate input list\n", stderr);
        goto cleanup;
    }
    for (int i = 0; i < source_count; ++i) {
        Vo4Source *source = &sources[i];
        DWORD size = GetFullPathNameW(inputs[i], 32768, full_path, NULL);
        if (size && size < 32768) {
            source->path = utf8_path(full_path);
            source->text = read_source(full_path);
        }
        if (!source->path || !source->text) {
            fprintf(stderr, "%s: could not read source\n", source->path ? source->path : "<source>");
            goto cleanup;
        }
        if (i == 0) {
            wcscpy(project.root, full_path);
            wchar_t *end = wcsrchr(project.root, L'\\');
            if (end) {
                *end = 0;
                end = wcsrchr(project.root, L'\\');
                if (end)
                    *end = 0;
            }
        }
    }
    c_path = with_extension(inputs[0], L".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], L".exe");
    DWORD length = GetTempPathW(MAX_PATH, temp_directory);
    if (length && length < MAX_PATH && GetTempFileNameW(temp_directory, L"vo4", 0, temp_path) &&
        GetTempFileNameW(temp_directory, L"vod", 0, declaration_path) &&
        GetTempFileNameW(temp_directory, L"vos", 0, symbol_path)) {
        generated = _wfopen(temp_path, L"w+b");
        declarations = _wfopen(declaration_path, L"w+b");
        symbols = _wfopen(symbol_path, L"w+b");
    }
    if (!destination)
        destination = c_path;
    if (!generated || !declarations || !symbols || !destination || (!emit_only && !exe_path)) {
        fprintf(stderr, "%s: could not prepare compiler output\n", sources[0].path);
    } else {
        NativeValidation native = {temp_path, headers, (size_t)header_count,
                                   libraries, (size_t)library_count, emit_only, NULL};
        if (vo4_generate_native_project_with_options(sources, (size_t)source_count, generated, !emit_only,
                                        load_project_module, &project, declarations, symbols,
                                        validate_native_output, &native, disabled_features)) {
            if (!save_c(generated, destination))
                fputs("could not save the generated C file\n", stderr);
            else if (emit_only || build_executable_with_native(destination, exe_path, native.snapshots))
                status = 0;
            else
                fputs("TCC failed to build the executable. The generated C file was retained.\n", stderr);
        }
        vo4_release_native_snapshots(native.snapshots);
    }
cleanup:
    if (generated)
        fclose(generated);
    if (declarations)
        fclose(declarations);
    if (symbols)
        fclose(symbols);
    if (*temp_path)
        DeleteFileW(temp_path);
    if (*declaration_path)
        DeleteFileW(declaration_path);
    if (*symbol_path)
        DeleteFileW(symbol_path);
    if (sources)
        release_sources(sources, (size_t)source_count);
    while (project.loaded) {
        LoadedModule *batch = project.loaded;
        project.loaded = batch->next;
        release_sources(batch->files, batch->count);
        free(batch);
    }
    free(c_path);
    free(exe_path);
    free(inputs);
    free(headers);
    free(libraries);
    return status;
usage:
    fputs("usage: vo4c [--no-weak-sets] [--no-weak-map-keys] [--c-header header.h ...] [--native-lib library ...] source.vo4 [more.vo4 ...]\n"
          "       vo4c --emit-c [--no-weak-sets] [--no-weak-map-keys] [--c-header header.h ...] [--native-lib library ...] source.vo4 [more.vo4 ...] [output.c]\n", stderr);
    status = 2;
    goto cleanup;
}

int main(void) {
    int argc, status;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 1;
    if (argc > 1 && (!wcscmp(argv[1], L"build") || !wcscmp(argv[1], L"update"))) {
        int update = !wcscmp(argv[1], L"update");
        int locked = 0, offline = 0, valid = 1;
        unsigned disabled_features = 0;
        const wchar_t *target = NULL;
        for (int i = 2; i < argc; i++) {
            if (!update && !wcscmp(argv[i], L"--locked") && !locked)
                locked = 1;
            else if (!update && !wcscmp(argv[i], L"--offline") && !offline)
                offline = 1;
            else if (!update && !wcscmp(argv[i], L"--no-weak-sets") && !(disabled_features & VO4_DISABLE_WEAK_SETS))
                disabled_features |= VO4_DISABLE_WEAK_SETS;
            else if (!update && !wcscmp(argv[i], L"--no-weak-map-keys") && !(disabled_features & VO4_DISABLE_WEAK_MAP_KEYS))
                disabled_features |= VO4_DISABLE_WEAK_MAP_KEYS;
            else if (update && !target && argv[i][0] != L'-')
                target = argv[i];
            else
                valid = 0;
        }
        if (!valid) {
            fputs("usage: vo4c build [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]\n"
                  "       vo4c update [dependency.path]\n", stderr);
            status = 2;
        } else {
            status = vo4_build_package(build_native_package, locked, offline, update, target, disabled_features);
        }
    } else {
        status = compile_file(argc, argv);
    }
    LocalFree(argv);
    return status;
}
