#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "../../common/package_build_internal.h"

static int reserved_output_name(const wchar_t *name) {
    if (!_wcsicmp(name, L"CON") || !_wcsicmp(name, L"PRN") ||
        !_wcsicmp(name, L"AUX") || !_wcsicmp(name, L"NUL"))
        return 1;
    return wcslen(name) == 4 &&
           (!_wcsnicmp(name, L"COM", 3) || !_wcsnicmp(name, L"LPT", 3)) &&
           ((name[3] >= L'1' && name[3] <= L'9') ||
            name[3] == 0x00b9 || name[3] == 0x00b2 || name[3] == 0x00b3);
}

typedef struct {
    Vo4BuildNativePackage build;
    const wchar_t *c_path, *exe_path;
    NativePaths *paths;
} PackageNativeBuild;

static int validate_and_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    PackageNativeBuild *build = context;
    (void)generated;
    return build->build(build->c_path, build->exe_path, declarations, symbols,
                        build->paths->headers, build->paths->header_count,
                        build->paths->libraries, build->paths->library_count);
}

int vo4_build_package(Vo4BuildNativePackage build_native,
                      int locked, int offline, int update, const wchar_t *target, unsigned disabled_features) {
    Graph graph = {0};
    NativePaths native_paths = {0};
    int status = 1, committed = 0;
    wchar_t cwd[32768], temp_dir[MAX_PATH], temp_c[MAX_PATH] = L"", temp_exe[MAX_PATH] = L"";
    wchar_t temp_declarations[MAX_PATH] = L"", temp_symbols[MAX_PATH] = L"";
    wchar_t *root = NULL, *build = NULL, *lock_path = NULL, *output = NULL, *name = NULL;
    HANDLE lock = INVALID_HANDLE_VALUE;
    FILE *generated = NULL, *declarations = NULL, *symbols = NULL;
    char *display = NULL;
    (void)offline;
    DWORD n = GetCurrentDirectoryW(32768, cwd);
    if (!n || n >= 32768 || !(root = package_canonical(cwd, 1)) ||
        !(build = package_join(root, L"build")) || !(lock_path = package_join(build, L".vo4-build.lock"))) {
        fputs("cannot prepare package build directory\n", stderr);
        goto cleanup;
    }
    if (!CreateDirectoryW(build, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        fprintf(stderr, "cannot create build directory (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    lock = CreateFileW(lock_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (lock == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "cannot lock package build (another build may be running; Windows error %lu)\n",
                GetLastError());
        goto cleanup;
    }
    Package *p = package_load(&graph, root);
    if (!p)
        goto cleanup;
    if (strcmp(p->manifest.kind, "application")) {
        fprintf(stderr, "%s: standalone library builds are not supported\n", p->manifest_path);
        goto cleanup;
    }
    if (!package_check_collisions(&graph))
        goto cleanup;
    if (update && target) {
        fputs("targeted dependency updates are not yet supported\n", stderr);
        goto cleanup;
    }
    if (!package_local_lock(&graph, p, update, locked))
        goto cleanup;
    if (update) {
        status = 0;
        goto cleanup;
    }
    name = package_wide(p->manifest.name);
    if (!name || reserved_output_name(name)) {
        fprintf(stderr, "%s: package name cannot be used as an executable name on Windows\n",
                p->manifest_path);
        goto cleanup;
    }
    wchar_t *exe_name = name ? malloc((wcslen(name) + 5) * sizeof(*exe_name)) : NULL;
    if (exe_name) {
        wcscpy(exe_name, name);
        wcscat(exe_name, L".exe");
        output = package_join(build, exe_name);
    }
    free(exe_name);
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    WIN32_FIND_DATAW existing;
    HANDLE found = FindFirstFileW(output, &existing);
    if (found != INVALID_HANDLE_VALUE) {
        const wchar_t *leaf = wcsrchr(output, L'\\');
        int conflict = (existing.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                       !leaf || wcscmp(leaf + 1, existing.cFileName);
        FindClose(found);
        if (conflict) {
            fprintf(stderr, "%s: executable name conflicts with an existing filesystem entry\n",
                    p->manifest_path);
            goto cleanup;
        }
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "%s: cannot check executable destination (Windows error %lu)\n",
                p->manifest_path, GetLastError());
        goto cleanup;
    }
    const Vo4Source *entry = NULL;
    size_t entry_count = 0;
    if (!package_entry_sources(&graph, p, &entry, &entry_count))
        goto cleanup;
    if (!package_collect_native_paths(&graph, p, &native_paths))
        goto cleanup;
    DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);
    if (!temp_length || temp_length >= MAX_PATH ||
        !GetTempFileNameW(temp_dir, L"voc", 0, temp_c) ||
        !GetTempFileNameW(temp_dir, L"vod", 0, temp_declarations) ||
        !GetTempFileNameW(temp_dir, L"vos", 0, temp_symbols) ||
        !GetTempFileNameW(build, L"vox", 0, temp_exe) ||
        !(generated = _wfopen(temp_c, L"w+b")) ||
        !(declarations = _wfopen(temp_declarations, L"w+b")) ||
        !(symbols = _wfopen(temp_symbols, L"w+b"))) {
        fputs("cannot create temporary build files\n", stderr);
        goto cleanup;
    }
    PackageNativeBuild native = {build_native, temp_c, temp_exe, &native_paths};
    if (!vo4_generate_scoped_native_project_with_options(entry, entry_count, generated, 1, p, package_resolve_module,
                                             package_load_module, &graph, declarations, symbols,
                                             validate_and_build, &native, disabled_features))
        goto cleanup;
    if (fclose(generated)) {
        generated = NULL;
        fputs("cannot finish generated C file\n", stderr);
        goto cleanup;
    }
    generated = NULL;
    if (fclose(declarations)) {
        declarations = NULL;
        fputs("cannot finish temporary declaration file\n", stderr);
        goto cleanup;
    }
    declarations = NULL;
    if (fclose(symbols)) {
        symbols = NULL;
        fputs("cannot finish temporary symbol file\n", stderr);
        goto cleanup;
    }
    symbols = NULL;
    display = package_utf8(output);
    if (!display) {
        fputs("cannot display executable path\n", stderr);
        goto cleanup;
    }
    if (!MoveFileExW(temp_exe, output, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fprintf(stderr, "cannot replace package executable (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    temp_exe[0] = 0;
    committed = 1;
    if (puts(display) == EOF || fflush(stdout)) {
        fputs("built executable but could not print its path\n", stderr);
        goto cleanup;
    }
    status = 0;
cleanup:
    if (generated)
        fclose(generated);
    if (declarations)
        fclose(declarations);
    if (symbols)
        fclose(symbols);
    if (*temp_c && !DeleteFileW(temp_c)) {
        fprintf(stderr, "cannot remove temporary C file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*temp_declarations && !DeleteFileW(temp_declarations)) {
        fprintf(stderr, "cannot remove temporary declaration file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*temp_symbols && !DeleteFileW(temp_symbols)) {
        fprintf(stderr, "cannot remove temporary symbol file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*temp_exe && !DeleteFileW(temp_exe)) {
        fprintf(stderr, "cannot remove temporary executable (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (status && !committed && output && GetFileAttributesW(output) != INVALID_FILE_ATTRIBUTES) {
        char *previous = package_utf8(output);
        fprintf(stderr, "previous executable preserved: %s\n", previous ? previous : "<path>");
        free(previous);
    } else if (status && !committed) {
        fputs("no executable was replaced by this build\n", stderr);
    }
    if (lock != INVALID_HANDLE_VALUE)
        CloseHandle(lock);
    free(display);
    free(name);
    free(output);
    free(lock_path);
    free(build);
    free(root);
    package_free_native_paths(&native_paths);
    package_free_graph(&graph);
    return status;
}
