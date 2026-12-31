#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "../../common/package_build_internal.h"

static int has_meo(const wchar_t *s) {
    size_t n = wcslen(s);
    return n > 4 && wcscmp(s + n - 4, L".meo") == 0;
}

int package_list_sources(ModuleDir *module, const wchar_t *dir) {
    wchar_t *pattern = package_join(dir, L"*");
    WIN32_FIND_DATAW data;
    HANDLE h = pattern ? FindFirstFileW(pattern, &data) : INVALID_HANDLE_VALUE;
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = 1;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && has_meo(data.cFileName) &&
            !package_add_source(module, dir, data.cFileName)) {
            ok = 0;
            break;
        }
    } while (FindNextFileW(h, &data));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = 0;
    FindClose(h);
    return ok;
}

int package_discover_modules(Package *p) {
    wchar_t *pattern = package_join(p->src, L"*");
    WIN32_FIND_DATAW data;
    if (!pattern)
        return 0;
    HANDLE h = FindFirstFileW(pattern, &data);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "%s: cannot enumerate src directory\n", p->manifest_path);
        return 0;
    }
    int ok = 1;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            !wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L".."))
            continue;
        if (!package_discover_directory(p, data.cFileName)) {
            ok = 0;
            break;
        }
    } while (FindNextFileW(h, &data));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = 0;
    FindClose(h);
    if (!ok)
        fprintf(stderr, "%s: cannot discover modules\n", p->manifest_path);
    return ok;
}

int package_entry_sources(Graph *g, Package *p, const MeoSource **entry_files, size_t *entry_count) {
    if (meo_package_kind_is_dependency(p->manifest.kind))
        return package_load_module(g, p, p->manifest.name, entry_files, entry_count);
    wchar_t *src = package_join(p->root, L"src");
    wchar_t *rel = p->manifest.entry ? package_wide(p->manifest.entry) : NULL;
    wchar_t *name = NULL, *tail = NULL;
    wchar_t full[32768];
    if (!p->manifest.entry) {
        name = package_wide(p->manifest.name);
        tail = name ? package_join(name, L"main.meo") : NULL;
        rel = tail ? package_join(L"src", tail) : NULL;
    }
    wchar_t *candidate = src && rel && package_relative_path(rel) ? package_join(p->root, rel) : NULL;
    DWORD n = candidate ? GetFullPathNameW(candidate, 32768, full, NULL) : 0;
    free(candidate);
    free(rel);
    free(name);
    free(tail);
    size_t prefix = src ? wcslen(src) : 0;
    if (!n || n >= 32768 || !src || wcsncmp(src, full, prefix) || full[prefix] != L'\\') {
        fprintf(stderr, "%s: entry must be a relative file inside src/<module>\n", p->manifest_path);
        free(src);
        return 0;
    }
    free(src);
    wchar_t *module = full + prefix + 1;
    wchar_t *leaf = wcschr(module, L'\\');
    if (!leaf || !leaf[1] || wcschr(leaf + 1, L'\\') || !has_meo(leaf + 1)) {
        fprintf(stderr, "%s: entry must be directly inside src/<module> and end in .meo\n",
                p->manifest_path);
        return 0;
    }
    *leaf++ = 0;
    char *module_name = package_utf8(module);
    char *filename = package_utf8(leaf);
    const MeoSource *files = NULL;
    size_t count = 0;
    int ok = module_name && filename && meo_valid_module_name(module_name) &&
             package_load_module(g, p, module_name, &files, &count);
    if (ok) {
        ok = 0;
        for (size_t i = 0; i < count; i++) {
            const char *part = strrchr(files[i].path, '\\');
            if (part && !strcmp(part + 1, filename)) {
                *entry_files = files;
                *entry_count = count;
                ok = 1;
                break;
            }
        }
    }
    if (!ok)
        fprintf(stderr, "%s: application entry does not name an accessible source file\n",
                p->manifest_path);
    free(module_name);
    free(filename);
    return ok;
}

