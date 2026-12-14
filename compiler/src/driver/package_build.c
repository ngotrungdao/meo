#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "compiler.h"
#include "package_manifest.h"
#include "package_build.h"

#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x00000080
#endif
typedef DWORD (WINAPI *FinalPathFn)(HANDLE, LPWSTR, DWORD, DWORD);

typedef struct Package Package;
typedef struct ModuleDir ModuleDir;
struct ModuleDir {
    char *name;
    wchar_t *path;
    Vo4Source *files;
    size_t count;
    ModuleDir *next;
};
struct Package {
    wchar_t *root, *src;
    char *manifest_path;
    Vo4Manifest manifest;
    ModuleDir *modules;
    Package **deps;
    size_t dep_count;
    size_t lock_id;
    size_t native_index;
    int loading;
    Package *next;
};
typedef struct {
    Package *packages;
} Graph;

static wchar_t *join(const wchar_t *a, const wchar_t *b) {
    size_t n = wcslen(a), m = wcslen(b);
    if (n > (SIZE_MAX / sizeof(wchar_t)) - m - 2)
        return NULL;
    wchar_t *p = malloc((n + m + 2) * sizeof(*p));
    if (p) {
        wcscpy(p, a);
        if (n && p[n - 1] != L'\\')
            p[n++] = L'\\';
        wcscpy(p + n, b);
    }
    return p;
}

static wchar_t *wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *p = n ? malloc((size_t)n * sizeof(*p)) : NULL;
    if (p && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, p, n)) {
        free(p);
        return NULL;
    }
    return p;
}

static char *utf8(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, NULL, 0, NULL, NULL);
    char *p = n ? malloc((size_t)n) : NULL;
    if (p && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, p, n, NULL, NULL)) {
        free(p);
        return NULL;
    }
    return p;
}

static wchar_t *canonical(const wchar_t *path, int directory) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    FinalPathFn final_path = kernel ? (FinalPathFn)GetProcAddress(kernel, "GetFinalPathNameByHandleW") : NULL;
    if (!final_path)
        return NULL;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, directory ? FILE_FLAG_BACKUP_SEMANTICS : 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    wchar_t *result = NULL;
    if (GetFileInformationByHandle(h, &info) &&
        !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == !!directory) {
        DWORD n = final_path(h, NULL, 0, 0);
        if (n && n < 32768) {
            result = malloc(((size_t)n + 1) * sizeof(*result));
            DWORD written = result ? final_path(h, result, n + 1, 0) : 0;
            if (result && (!written || written > n)) {
                free(result);
                result = NULL;
            } else if (result && !wcsncmp(result, L"\\\\?\\UNC\\", 8)) {
                memmove(result + 2, result + 8, (wcslen(result + 8) + 1) * sizeof(*result));
                result[0] = result[1] = L'\\';
            } else if (result && !wcsncmp(result, L"\\\\?\\", 4)) {
                memmove(result, result + 4, (wcslen(result + 4) + 1) * sizeof(*result));
            }
        }
    }
    CloseHandle(h);
    return result;
}

static int inside(const wchar_t *root, const wchar_t *path) {
    size_t n = wcslen(root);
    return wcsncmp(root, path, n) == 0 && path[n] == L'\\';
}

static char *read_file(const wchar_t *path, int *length) {
    FILE *f = _wfopen(path, L"rb");
    char *text = NULL;
    long n;
    if (!f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n <= INT_MAX - 10 &&
        !fseek(f, 0, SEEK_SET)) {
        text = malloc((size_t)n + 1);
        if (text) {
            if (fread(text, 1, (size_t)n, f) != (size_t)n || memchr(text, 0, (size_t)n)) {
                free(text);
                text = NULL;
            } else {
                text[n] = 0;
                if (length)
                    *length = (int)n;
            }
        }
    }
    if (fclose(f) && text) {
        free(text);
        text = NULL;
    }
    return text;
}

static int relative_path(const wchar_t *p) {
    return *p && *p != L'\\' && *p != L'/' && !wcschr(p, L':');
}

static int reserved_output_name(const wchar_t *name) {
    if (!_wcsicmp(name, L"CON") || !_wcsicmp(name, L"PRN") ||
        !_wcsicmp(name, L"AUX") || !_wcsicmp(name, L"NUL"))
        return 1;
    return wcslen(name) == 4 &&
           (!_wcsnicmp(name, L"COM", 3) || !_wcsnicmp(name, L"LPT", 3)) &&
           ((name[3] >= L'1' && name[3] <= L'9') ||
            name[3] == 0x00b9 || name[3] == 0x00b2 || name[3] == 0x00b3);
}

static int has_vo4(const wchar_t *s) {
    size_t n = wcslen(s);
    return n > 4 && wcscmp(s + n - 4, L".vo4") == 0;
}

static int has_sources(const wchar_t *dir) {
    wchar_t *pattern = join(dir, L"*");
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

static int discover(Package *p) {
    wchar_t *pattern = join(p->src, L"*");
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
        wchar_t *dir = join(p->src, data.cFileName);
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
        if (!m || !(m->name = utf8(data.cFileName))) {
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

typedef struct {
    const char *name;
    toml_datum_t value;
} Dependency;

static int compare_deps(const void *a, const void *b) {
    return strcmp(((const Dependency *)a)->name, ((const Dependency *)b)->name);
}

static Package *load_package(Graph *g, const wchar_t *path) {
    wchar_t *root = canonical(path, 1);
    if (!root) {
        char *display = utf8(path);
        fprintf(stderr, "cannot access package directory: %s\n", display ? display : "<path>");
        free(display);
        return NULL;
    }
    for (Package *p = g->packages; p; p = p->next) {
        if (!wcscmp(p->root, root)) {
            free(root);
            if (p->loading) {
                fprintf(stderr, "%s: dependency cycle\n", p->manifest_path);
                return NULL;
            }
            return p;
        }
    }
    Package *p = calloc(1, sizeof(*p));
    if (!p) {
        free(root);
        fputs("out of memory loading package\n", stderr);
        return NULL;
    }
    p->root = root;
    p->lock_id = SIZE_MAX;
    p->native_index = SIZE_MAX;
    p->loading = 1;
    p->next = g->packages;
    g->packages = p;
    wchar_t *manifest_file = join(root, L"vo4.toml");
    wchar_t *src = join(root, L"src");
    p->manifest_path = manifest_file ? utf8(manifest_file) : NULL;
    p->src = src ? canonical(src, 1) : NULL;
    int length = 0;
    char *text = manifest_file ? read_file(manifest_file, &length) : NULL;
    free(manifest_file);
    free(src);
    if (!p->manifest_path || !p->src || !text) {
        fprintf(stderr, "%s: cannot read manifest or access src directory\n",
                p->manifest_path ? p->manifest_path : "<package>");
        free(text);
        return NULL;
    }
    int ok = vo4_parse_manifest(&p->manifest, p->manifest_path, text, length);
    free(text);
    if (!ok)
        return NULL;
    if (!vo4_valid_module_name(p->manifest.name)) {
        fprintf(stderr, "%s: invalid package name '%s'\n", p->manifest_path, p->manifest.name);
        return NULL;
    }
    if (!discover(p))
        return NULL;
    toml_datum_t deps = p->manifest.dependencies;
    if (deps.type == TOML_TABLE && deps.u.tab.size) {
        p->deps = calloc((size_t)deps.u.tab.size, sizeof(*p->deps));
        Dependency *sorted = calloc((size_t)deps.u.tab.size, sizeof(*sorted));
        if (!p->deps || !sorted) {
            free(sorted);
            fputs("out of memory loading dependencies\n", stderr);
            return NULL;
        }
        for (int i = 0; i < deps.u.tab.size; i++) {
            sorted[i].name = deps.u.tab.key[i];
            sorted[i].value = deps.u.tab.value[i];
        }
        qsort(sorted, (size_t)deps.u.tab.size, sizeof(*sorted), compare_deps);
        for (int i = 0; i < deps.u.tab.size; i++) {
            toml_datum_t d = sorted[i].value;
            Vo4Dependency spec;
            if (!vo4_parse_dependency(&spec, d, p->manifest_path, sorted[i].name)) {
                free(sorted);
                return NULL;
            }
            if (spec.git) {
                fprintf(stderr, "%s: Git dependencies are not yet supported\n", p->manifest_path);
                free(sorted);
                return NULL;
            }
            wchar_t *rel = wide(spec.path);
            wchar_t *dep_path = rel && relative_path(rel) ? join(root, rel) : NULL;
            free(rel);
            if (!dep_path) {
                fprintf(stderr, "%s: dependency %s must have a relative path\n",
                        p->manifest_path, sorted[i].name);
                free(sorted);
                return NULL;
            }
            Package *dep = load_package(g, dep_path);
            free(dep_path);
            if (!dep) {
                free(sorted);
                return NULL;
            }
            if (strcmp(sorted[i].name, dep->manifest.name) ||
                strcmp(dep->manifest.kind, "library")) {
                fprintf(stderr, "%s: dependency %s must match a library package name\n",
                        p->manifest_path, sorted[i].name);
                free(sorted);
                return NULL;
            }
            p->deps[p->dep_count++] = dep;
        }
        free(sorted);
    }
    p->loading = 0;
    return p;
}

static int collisions(Graph *g) {
    for (Package *p = g->packages; p; p = p->next) {
        for (size_t i = 0; i <= p->dep_count; i++) {
            Package *a = i ? p->deps[i - 1] : p;
            for (ModuleDir *m = a->modules; m; m = m->next) {
                for (size_t j = i + 1; j <= p->dep_count; j++) {
                    Package *b = p->deps[j - 1];
                    if (a == b)
                        continue;
                    for (ModuleDir *n = b->modules; n; n = n->next) {
                        if (!strcmp(m->name, n->name)) {
                            fprintf(stderr, "%s: module '%s' is visible from both %s and %s\n",
                                    p->manifest_path, m->name, a->manifest_path, b->manifest_path);
                            return 0;
                        }
                    }
                }
            }
        }
    }
    return 1;
}

static const void *resolve_module(void *context, const void *requester, const char *name) {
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

static int load_module(void *context, const void *owner, const char *name,
                       const Vo4Source **files, size_t *count) {
    (void)context;
    const Package *p = owner;
    ModuleDir *m = p->modules;
    while (m && strcmp(m->name, name))
        m = m->next;
    if (!m)
        return 0;
    if (!m->files) {
        wchar_t *pattern = join(m->path, L"*");
        WIN32_FIND_DATAW data;
        HANDLE h = pattern ? FindFirstFileW(pattern, &data) : INVALID_HANDLE_VALUE;
        free(pattern);
        if (h == INVALID_HANDLE_VALUE)
            return 0;
        int ok = 1;
        do {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !has_vo4(data.cFileName))
                continue;
            wchar_t *path = join(m->path, data.cFileName);
            wchar_t *actual = path ? canonical(path, 0) : NULL;
            if (!actual || !inside(p->src, actual)) {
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
            s->path = utf8(path);
            s->text = read_file(actual, NULL);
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

static void free_graph(Graph *g) {
    while (g->packages) {
        Package *p = g->packages;
        g->packages = p->next;
        while (p->modules) {
            ModuleDir *m = p->modules;
            p->modules = m->next;
            for (size_t i = 0; i < m->count; i++) {
                free((void *)m->files[i].path);
                free((void *)m->files[i].text);
            }
            free(m->files);
            free(m->name);
            free(m->path);
            free(m);
        }
        free(p->deps);
        vo4_free_manifest(&p->manifest);
        free(p->manifest_path);
        free(p->src);
        free(p->root);
        free(p);
    }
}

static void order_packages(Package *p, Package **ordered, size_t *count) {
    if (p->lock_id != SIZE_MAX)
        return;
    p->lock_id = *count;
    ordered[(*count)++] = p;
    for (size_t i = 0; i < p->dep_count; i++)
        order_packages(p->deps[i], ordered, count);
}

static int write_string(FILE *file, const char *text) {
    if (fputc('"', file) == EOF)
        return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\') {
            if (fputc('\\', file) == EOF || fputc(*p, file) == EOF)
                return 0;
        } else if (*p < 0x20 || *p == 0x7f) {
            if (fprintf(file, "\\u%04x", (unsigned)*p) < 0)
                return 0;
        } else if (fputc(*p, file) == EOF) {
            return 0;
        }
    }
    return fputc('"', file) != EOF;
}

static int write_local_lock(FILE *file, Graph *graph, Package *root) {
    size_t count = 0, capacity = 0;
    for (Package *p = graph->packages; p; p = p->next)
        capacity++;
    Package **packages = calloc(capacity, sizeof(*packages));
    if (!packages)
        return 0;
    order_packages(root, packages, &count);
    int ok = fprintf(file, "format = 1\n") >= 0;
    for (size_t i = 0; ok && i < count; i++) {
        Package *p = packages[i];
        ok = fprintf(file, "\n[[packages]]\nid = %llu\nname = ",
                     (unsigned long long)i) >= 0 &&
             write_string(file, p->manifest.name) &&
             fputs("\nkind = ", file) != EOF &&
             write_string(file, p->manifest.kind) && fputc('\n', file) != EOF;
        for (size_t j = 0; ok && j < p->dep_count; j++) {
            Package *dep = p->deps[j];
            toml_datum_t item = toml_get(p->manifest.dependencies, dep->manifest.name);
            toml_datum_t path = toml_get(item, "path");
            if (path.type != TOML_STRING) {
                fputs("cannot lock an unsupported dependency\n", stderr);
                ok = 0;
                break;
            }
            ok = fprintf(file, "\n[[edges]]\nfrom = %llu\nto = %llu\nname = ",
                         (unsigned long long)i, (unsigned long long)dep->lock_id) >= 0 &&
                 write_string(file, dep->manifest.name) &&
                 fputs("\npath = ", file) != EOF &&
                 write_string(file, path.u.str.ptr) && fputc('\n', file) != EOF;
        }
    }
    free(packages);
    return ok;
}

static int lock_equal(toml_datum_t a, toml_datum_t b) {
    if (a.type != b.type)
        return 0;
    if (a.type == TOML_INT64)
        return a.u.int64 == b.u.int64;
    if (a.type == TOML_STRING)
        return a.u.str.len == b.u.str.len &&
               !memcmp(a.u.str.ptr, b.u.str.ptr, (size_t)a.u.str.len);
    if (a.type == TOML_ARRAY) {
        if (a.u.arr.size != b.u.arr.size)
            return 0;
        for (int i = 0; i < a.u.arr.size; i++)
            if (!lock_equal(a.u.arr.elem[i], b.u.arr.elem[i]))
                return 0;
        return 1;
    }
    if (a.type == TOML_TABLE) {
        if (a.u.tab.size != b.u.tab.size)
            return 0;
        for (int i = 0; i < a.u.tab.size; i++) {
            int j;
            for (j = 0; j < b.u.tab.size; j++)
                if (a.u.tab.len[i] == b.u.tab.len[j] &&
                    !memcmp(a.u.tab.key[i], b.u.tab.key[j], (size_t)a.u.tab.len[i]))
                    break;
            if (j == b.u.tab.size || !lock_equal(a.u.tab.value[i], b.u.tab.value[j]))
                return 0;
        }
        return 1;
    }
    return 0;
}

static int local_lock(Graph *graph, Package *root, int update, int locked) {
    wchar_t temporary[MAX_PATH] = L"";
    wchar_t *path = join(root->root, L"vo4.lock");
    FILE *file = NULL;
    char *expected = NULL, *actual = NULL;
    int expected_length = 0, actual_length = 0, ok = 0;
    if (!path) {
        fputs("cannot allocate lockfile path\n", stderr);
        goto cleanup;
    }
    DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "cannot access vo4.lock (Windows error %lu)\n", error);
            goto cleanup;
        }
        if (!update && !locked) {
            ok = 1;
            goto cleanup;
        }
        if (locked) {
            fputs("vo4.lock is missing; run vo4c update\n", stderr);
            goto cleanup;
        }
    } else if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        fputs("vo4.lock must be a file\n", stderr);
        goto cleanup;
    }
    if (!GetTempFileNameW(root->root, L"vol", 0, temporary) ||
        !(file = _wfopen(temporary, L"wb"))) {
        fputs("cannot create temporary lockfile\n", stderr);
        goto cleanup;
    }
    if (!write_local_lock(file, graph, root)) {
        fputs("cannot write temporary lockfile\n", stderr);
        goto cleanup;
    }
    if (fclose(file)) {
        file = NULL;
        fputs("cannot finish temporary lockfile\n", stderr);
        goto cleanup;
    }
    file = NULL;
    if (update) {
        if (!MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            fprintf(stderr, "cannot replace vo4.lock (Windows error %lu)\n", GetLastError());
            goto cleanup;
        }
        temporary[0] = 0;
        if (puts("updated vo4.lock") == EOF || fflush(stdout)) {
            fputs("updated vo4.lock but could not report success\n", stderr);
            goto cleanup;
        }
        ok = 1;
        goto cleanup;
    }
    expected = read_file(temporary, &expected_length);
    actual = read_file(path, &actual_length);
    if (!expected || !actual) {
        fputs("cannot read vo4.lock or its expected graph\n", stderr);
        goto cleanup;
    }
    toml_result_t expected_doc = toml_parse(expected, expected_length);
    toml_result_t actual_doc = toml_parse(actual, actual_length);
    if (!expected_doc.ok) {
        fprintf(stderr, "cannot parse generated lockfile: %s\n", expected_doc.errmsg);
    } else if (!actual_doc.ok) {
        fprintf(stderr, "invalid vo4.lock: %s\n", actual_doc.errmsg);
    } else if (!lock_equal(expected_doc.toptab, actual_doc.toptab)) {
        fputs("vo4.lock is stale; run vo4c update\n", stderr);
    } else {
        ok = 1;
    }
    toml_free(expected_doc);
    toml_free(actual_doc);
cleanup:
    if (file && fclose(file))
        fputs("cannot close temporary lockfile\n", stderr);
    if (*temporary && !DeleteFileW(temporary)) {
        fprintf(stderr, "cannot remove temporary lockfile (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    free(expected);
    free(actual);
    free(path);
    return ok;
}

static int entry_sources(Graph *g, Package *p, const Vo4Source **entry_files, size_t *entry_count) {
    wchar_t *src = join(p->root, L"src");
    wchar_t *rel = p->manifest.entry ? wide(p->manifest.entry) : NULL;
    wchar_t *name = NULL, *tail = NULL;
    wchar_t full[32768];
    if (!p->manifest.entry) {
        name = wide(p->manifest.name);
        tail = name ? join(name, L"main.vo4") : NULL;
        rel = tail ? join(L"src", tail) : NULL;
    }
    wchar_t *candidate = src && rel && relative_path(rel) ? join(p->root, rel) : NULL;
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
    char *module_name = utf8(module);
    char *filename = utf8(leaf);
    const Vo4Source *files = NULL;
    size_t count = 0;
    int ok = module_name && filename && vo4_valid_module_name(module_name) &&
             load_module(g, p, module_name, &files, &count);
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

typedef struct {
    const wchar_t **headers, **libraries;
    size_t header_count, library_count;
} NativePaths;

static void free_native_paths(NativePaths *paths) {
    for (size_t i = 0; i < paths->header_count; i++)
        free((void *)paths->headers[i]);
    for (size_t i = 0; i < paths->library_count; i++)
        free((void *)paths->libraries[i]);
    free(paths->headers);
    free(paths->libraries);
}

static void native_preorder(Package *p, Package **order, size_t *count) {
    if (p->native_index != SIZE_MAX)
        return;
    p->native_index = *count;
    order[(*count)++] = p;
    for (size_t i = 0; i < p->dep_count; i++)
        native_preorder(p->deps[i], order, count);
}

static int append_native_paths(Package *p, toml_datum_t entries, const char *field,
                               const wchar_t ***paths, size_t *count) {
    if (entries.type == TOML_UNKNOWN)
        return 1;
    for (int i = 0; i < entries.u.arr.size; i++) {
        const char *item = entries.u.arr.elem[i].u.str.ptr;
        wchar_t *rel = wide(item);
        wchar_t *candidate = rel && relative_path(rel) ? join(p->root, rel) : NULL;
        wchar_t *path = candidate ? canonical(candidate, 0) : NULL;
        free(rel);
        free(candidate);
        if (!path || !inside(p->root, path)) {
            fprintf(stderr, "%s: native.%s path '%s' must name a file inside the package\n",
                    p->manifest_path, field, item);
            free(path);
            return 0;
        }
        int duplicate = 0;
        for (size_t j = 0; j < *count; j++)
            if (!wcscmp((*paths)[j], path)) {
                duplicate = 1;
                break;
            }
        if (duplicate) {
            free(path);
            continue;
        }
        if (*count == SIZE_MAX / sizeof(**paths)) {
            free(path);
            fputs("too many package native paths\n", stderr);
            return 0;
        }
        const wchar_t **grown = realloc((void *)*paths, (*count + 1) * sizeof(**paths));
        if (!grown) {
            free(path);
            fputs("out of memory collecting package native paths\n", stderr);
            return 0;
        }
        *paths = grown;
        (*paths)[(*count)++] = path;
    }
    return 1;
}

static int collect_native_paths(Graph *g, Package *root, NativePaths *paths) {
    size_t total = 0, count = 0;
    for (Package *p = g->packages; p; p = p->next)
        total++;
    Package **order = calloc(total, sizeof(*order));
    size_t *incoming = calloc(total, sizeof(*incoming));
    if (!order || !incoming) {
        free(order);
        free(incoming);
        fputs("out of memory ordering package native paths\n", stderr);
        return 0;
    }
    native_preorder(root, order, &count);
    for (size_t i = 0; i < count; i++)
        for (size_t j = 0; j < order[i]->dep_count; j++)
            incoming[order[i]->deps[j]->native_index]++;
    int ok = 1;
    for (size_t processed = 0; processed < count; processed++) {
        size_t i = 0;
        while (i < count && incoming[i] != 0)
            i++;
        if (i == count) {
            fputs("cannot order package native dependencies\n", stderr);
            ok = 0;
            break;
        }
        Package *p = order[i];
        incoming[i] = SIZE_MAX;
        if (!append_native_paths(p, p->manifest.native_headers, "headers", &paths->headers, &paths->header_count) ||
            !append_native_paths(p, p->manifest.native_libraries, "libraries", &paths->libraries, &paths->library_count)) {
            ok = 0;
            break;
        }
        for (size_t j = 0; j < p->dep_count; j++)
            incoming[p->deps[j]->native_index]--;
    }
    free(order);
    free(incoming);
    return ok;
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
    if (!n || n >= 32768 || !(root = canonical(cwd, 1)) ||
        !(build = join(root, L"build")) || !(lock_path = join(build, L".vo4-build.lock"))) {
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
    Package *p = load_package(&graph, root);
    if (!p)
        goto cleanup;
    if (strcmp(p->manifest.kind, "application")) {
        fprintf(stderr, "%s: standalone library builds are not supported\n", p->manifest_path);
        goto cleanup;
    }
    if (!collisions(&graph))
        goto cleanup;
    if (update && target) {
        fputs("targeted dependency updates are not yet supported\n", stderr);
        goto cleanup;
    }
    if (!local_lock(&graph, p, update, locked))
        goto cleanup;
    if (update) {
        status = 0;
        goto cleanup;
    }
    name = wide(p->manifest.name);
    if (!name || reserved_output_name(name)) {
        fprintf(stderr, "%s: package name cannot be used as an executable name on Windows\n",
                p->manifest_path);
        goto cleanup;
    }
    wchar_t *exe_name = name ? malloc((wcslen(name) + 5) * sizeof(*exe_name)) : NULL;
    if (exe_name) {
        wcscpy(exe_name, name);
        wcscat(exe_name, L".exe");
        output = join(build, exe_name);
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
    if (!entry_sources(&graph, p, &entry, &entry_count))
        goto cleanup;
    if (!collect_native_paths(&graph, p, &native_paths))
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
    if (!vo4_generate_scoped_native_project_with_options(entry, entry_count, generated, 1, p, resolve_module,
                                             load_module, &graph, declarations, symbols,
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
    display = utf8(output);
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
        char *previous = utf8(output);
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
    free_native_paths(&native_paths);
    free_graph(&graph);
    return status;
}
