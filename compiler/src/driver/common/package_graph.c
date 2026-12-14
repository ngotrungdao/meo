#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

typedef struct {
    const char *name;
    toml_datum_t value;
} Dependency;

static int compare_deps(const void *a, const void *b) {
    return strcmp(((const Dependency *)a)->name, ((const Dependency *)b)->name);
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

Package *package_load(Graph *g, const wchar_t *path) {
    wchar_t *root = package_canonical(path, 1);
    if (!root) {
        char *display = package_utf8(path);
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
    wchar_t *manifest_file = package_join(root, L"vo4.toml");
    wchar_t *src = package_join(root, L"src");
    p->manifest_path = manifest_file ? package_utf8(manifest_file) : NULL;
    p->src = src ? package_canonical(src, 1) : NULL;
    int length = 0;
    char *text = manifest_file ? package_read_file(manifest_file, &length) : NULL;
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
    if (!package_discover_modules(p))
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
            wchar_t *rel = package_wide(spec.path);
            wchar_t *dep_path = rel && package_relative_path(rel) ? package_join(root, rel) : NULL;
            free(rel);
            if (!dep_path) {
                fprintf(stderr, "%s: dependency %s must have a relative path\n",
                        p->manifest_path, sorted[i].name);
                free(sorted);
                return NULL;
            }
            Package *dep = package_load(g, dep_path);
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

int package_check_collisions(Graph *g) {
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

Package *package_prepare_build(Graph *graph, const wchar_t *root, int update,
                               int targeted_update, int locked) {
    Package *package = package_load(graph, root);
    if (!package)
        return NULL;
    if (strcmp(package->manifest.kind, "application")) {
        fprintf(stderr, "%s: standalone library builds are not supported\n", package->manifest_path);
        return NULL;
    }
    if (!package_check_collisions(graph))
        return NULL;
    if (update && targeted_update) {
        fputs("targeted dependency updates are not yet supported\n", stderr);
        return NULL;
    }
    if (!package_local_lock(graph, package, update, locked))
        return NULL;
    return package;
}

void package_free_graph(Graph *g) {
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

