#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

static int has_vo4(const wchar_t *s) {
    size_t n = wcslen(s);
    return n > 4 && wcscmp(s + n - 4, L".vo4") == 0;
}

static int has_sources(const wchar_t *dir) {
    wchar_t *pattern = package_join(dir, L"*");
    WIN32_FIND_DATAW data;
    if (!pattern)
        return -1;
    HANDLE h = FindFirstFileW(pattern, &data);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    int found = 0;
    do {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && has_vo4(data.cFileName)) {
            found = 1;
            break;
        }
    } while (FindNextFileW(h, &data));
    DWORD error = GetLastError();
    FindClose(h);
    return !found && error != ERROR_NO_MORE_FILES ? -1 : found;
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
        wchar_t *dir = package_join(p->src, data.cFileName);
        int present = dir ? has_sources(dir) : -1;
        if (present < 0) {
            free(dir);
            ok = 0;
            break;
        }
        if (!present) {
            free(dir);
            continue;
        }
        ModuleDir *m = calloc(1, sizeof(*m));
        if (!m || !(m->name = package_utf8(data.cFileName))) {
            free(m);
            free(dir);
            ok = 0;
            break;
        }
        m->path = dir;
        ModuleDir **slot = &p->modules;
        while (*slot && strcmp((*slot)->name, m->name) < 0)
            slot = &(*slot)->next;
        m->next = *slot;
        *slot = m;
    } while (FindNextFileW(h, &data));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = 0;
    FindClose(h);
    if (!ok)
        fprintf(stderr, "%s: cannot discover modules\n", p->manifest_path);
    return ok;
}

const void *package_resolve_module(void *context, const void *requester, const char *name) {
    (void)context;
    const Package *p = requester;
    for (size_t i = 0; i <= p->dep_count; i++) {
        Package *owner = i ? p->deps[i - 1] : (Package *)p;
        for (ModuleDir *m = owner->modules; m; m = m->next)
            if (!strcmp(m->name, name))
                return owner;
    }
    return NULL;
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(((const Vo4Source *)a)->path, ((const Vo4Source *)b)->path);
}

int package_load_module(void *context, const void *owner, const char *name,
                       const Vo4Source **files, size_t *count) {
    (void)context;
    const Package *p = owner;
    ModuleDir *m = p->modules;
    while (m && strcmp(m->name, name))
        m = m->next;
    if (!m)
        return 0;
    if (!m->files) {
        wchar_t *pattern = package_join(m->path, L"*");
        WIN32_FIND_DATAW data;
        HANDLE h = pattern ? FindFirstFileW(pattern, &data) : INVALID_HANDLE_VALUE;
        free(pattern);
        if (h == INVALID_HANDLE_VALUE)
            return 0;
        int ok = 1;
        do {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !has_vo4(data.cFileName))
                continue;
            wchar_t *path = package_join(m->path, data.cFileName);
            wchar_t *actual = path ? package_canonical(path, 0) : NULL;
            if (!actual || !package_inside(p->src, actual)) {
                fprintf(stderr, "%s: source in module %s is inaccessible or escapes src\n",
                        p->manifest_path, name);
                free(path);
                free(actual);
                ok = 0;
                break;
            }
            Vo4Source *grown = realloc(m->files, (m->count + 1) * sizeof(*grown));
            if (!grown) {
                free(path);
                free(actual);
                ok = 0;
                break;
            }
            m->files = grown;
            Vo4Source *s = &m->files[m->count++];
            s->path = package_utf8(path);
            s->text = package_read_file(actual, NULL);
            free(path);
            free(actual);
            if (!s->path || !s->text) {
                ok = 0;
                break;
            }
        } while (FindNextFileW(h, &data));
        if (ok && GetLastError() != ERROR_NO_MORE_FILES)
            ok = 0;
        FindClose(h);
        if (!ok || !m->count) {
            fprintf(stderr, "%s: cannot load module %s\n", p->manifest_path, name);
            return 0;
        }
        qsort(m->files, m->count, sizeof(*m->files), compare_sources);
    }
    *files = m->files;
    *count = m->count;
    return 1;
}

int package_entry_sources(Graph *g, Package *p, const Vo4Source **entry_files, size_t *entry_count) {
    wchar_t *src = package_join(p->root, L"src");
    wchar_t *rel = p->manifest.entry ? package_wide(p->manifest.entry) : NULL;
    wchar_t *name = NULL, *tail = NULL;
    wchar_t full[32768];
    if (!p->manifest.entry) {
        name = package_wide(p->manifest.name);
        tail = name ? package_join(name, L"main.vo4") : NULL;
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
    if (!leaf || !leaf[1] || wcschr(leaf + 1, L'\\') || !has_vo4(leaf + 1)) {
        fprintf(stderr, "%s: entry must be directly inside src/<module> and end in .vo4\n",
                p->manifest_path);
        return 0;
    }
    *leaf++ = 0;
    char *module_name = package_utf8(module);
    char *filename = package_utf8(leaf);
    const Vo4Source *files = NULL;
    size_t count = 0;
    int ok = module_name && filename && vo4_valid_module_name(module_name) &&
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

