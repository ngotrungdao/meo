#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "../host/windows/driver_internal.h"
#include "../host/windows/native_headers.h"
#include "../host/windows/native_libraries.h"
#include "../common/package_build.h"
#include "../target/target.h"

static wchar_t *with_extension(const wchar_t *path, const wchar_t *extension) {
    size_t base = wcslen(path) - 4;
    wchar_t *result = malloc((base + wcslen(extension) + 1) * sizeof(*result));
    if (result) {
        memcpy(result, path, base * sizeof(*result));
        wcscpy(result + base, extension);
    }
    return result;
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
    if (emit_only && source_count > 1 && driver_has_extension(inputs[source_count - 1], L".c"))
        destination = inputs[--source_count];
    if (!source_count)
        goto usage;
    for (int i = 0; i < source_count; ++i)
        if (!driver_has_extension(inputs[i], L".vo4"))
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
            source->path = driver_utf8_path(full_path);
            source->text = driver_read_source(full_path);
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
    exe_path = emit_only ? NULL : with_extension(inputs[0], vo4_current_target()->executable_suffix_wide);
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
                                        driver_load_project_module, &project, declarations, symbols,
                                        driver_validate_native_output, &native, disabled_features)) {
            if (!driver_save_c(generated, destination))
                fputs("could not save the generated C file\n", stderr);
            else if (emit_only || driver_build_executable_with_native(destination, exe_path, native.snapshots))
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
        driver_release_sources(sources, (size_t)source_count);
    while (project.loaded) {
        LoadedModule *batch = project.loaded;
        project.loaded = batch->next;
        driver_release_sources(batch->files, batch->count);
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
            status = vo4_build_package(driver_build_native_package, locked, offline, update, target, disabled_features);
        }
    } else {
        status = compile_file(argc, argv);
    }
    LocalFree(argv);
    return status;
}
