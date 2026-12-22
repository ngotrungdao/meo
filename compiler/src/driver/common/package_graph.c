#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static Package *package_load(Graph *g, const PackagePath *path, const PackagePath *stdlib_root);

static int has_module(const Package *p, const char *name) {
    for (ModuleDir *m = p->modules; m; m = m->next)
        if (!strcmp(m->name, name))
            return 1;
    return 0;
}

/* Standard providers live in the build graph for cleanup, outside the
   consumer dependency edges and the application lockfile. */
static Package *resolve_standard(Graph *g, const char *name) {
    StandardPackage id = standard_package_named(name);
    if (id == STD_PACKAGE_COUNT)
        return NULL;
    if (g->providers[id])
        return g->providers[id];
    PackagePath *path = package_stdlib_path();
    PackagePath *root = path ? package_canonical(path, 1) : NULL;
    PackagePath *dir = root ? package_join_utf8(root, name) : NULL;
    Package *p = dir ? package_load(g, dir, root) : NULL;
    free(dir);
    free(root);
    free(path);
    if (!p || !package_check_collisions(g))
        return NULL;
    if (strcmp(p->manifest.name, name) || !has_module(p, name)) {
        fprintf(stderr, "%s: expected standard package and entry module '%s'\n", p->manifest_path, name);
        return NULL;
    }
    g->providers[id] = p;
    return p;
}

const void *package_resolve_module(void *context, const void *requester, const char *name) {
    if (!strncmp(name, "std.", 4)) {
        Package *provider = resolve_standard(context, name + 4);
        Package *from = (Package *)requester;
        if (!provider || !from || from == provider)
            return provider;
        Package *dep;
        for (size_t i = 0; (dep = package_native_dependency(from, i)); i++)
            if (dep == provider)
                return provider;
        /* Each distinct provider occupies one catalog slot at most. */
        from->imports[from->import_count++] = provider;
        return provider;
    }
    const Package *p = requester;
    for (size_t i = 0; i <= p->dep_count; i++) {
        const Package *owner = i ? p->deps[i - 1] : p;
        if (!has_module(owner, name))
            continue;
        if (owner->standard_entry && !strcmp(owner->manifest.name, name))
            return &standard_import_redirect;
        return owner;
    }
    return NULL;
}

static Package *package_load(Graph *g, const PackagePath *path, const PackagePath *stdlib_root) {
    PackagePath *root = package_canonical(path, 1);
    if (!root) {
        char *display = package_path_to_utf8(path);
        fprintf(stderr, "cannot access package directory: %s\n", display ? display : "<path>");
        free(display);
        return NULL;
    }
    if (stdlib_root && !package_inside(stdlib_root, root)) {
        free(root);
        fputs("standard package escapes the installed standard library\n", stderr);
        return NULL;
    }
    for (Package *p = g->packages; p; p = p->next) {
        if (p->standard == !!stdlib_root && package_path_equal(p->root, root)) {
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
    p->standard = !!stdlib_root;
    p->lock_id = SIZE_MAX;
    p->native_index = SIZE_MAX;
    p->loading = 1;
    p->next = g->packages;
    g->packages = p;
    PackagePath *manifest_file = package_join_utf8(root, "vo4.toml");
    PackagePath *src = package_join_utf8(root, "src");
    p->manifest_path = manifest_file ? package_path_to_utf8(manifest_file) : NULL;
    p->src = src ? package_canonical(src, 1) : NULL;
    if (stdlib_root) {
        PackagePath *actual = manifest_file ? package_canonical(manifest_file, 0) : NULL;
        int inside = actual && package_inside(root, actual) && p->src && package_inside(root, p->src);
        free(actual);
        if (!inside) {
            fprintf(stderr, "%s: standard package requires a local manifest and src directory\n",
                    p->manifest_path ? p->manifest_path : "<package>");
            free(manifest_file);
            free(src);
            return NULL;
        }
    }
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
    if (stdlib_root && strcmp(p->manifest.kind, "library")) {
        fprintf(stderr, "%s: standard packages must be source libraries\n", p->manifest_path);
        return NULL;
    }
    if (stdlib_root && p->manifest.stdlib_revision != VO4_STDLIB_REVISION) {
        if (p->manifest.stdlib_revision)
            fprintf(stderr, "%s: incompatible standard library revision %lld", p->manifest_path,
                    (long long)p->manifest.stdlib_revision);
        else
            fprintf(stderr, "%s: missing package.stdlib_revision", p->manifest_path);
        fprintf(stderr, ", compiler requires revision %d. Install the matching stdlib directory.\n",
                VO4_STDLIB_REVISION);
        return NULL;
    }
    /* A helper or a nested library with the same name is still ordinary. */
    if (stdlib_root && standard_package_named(p->manifest.name) != STD_PACKAGE_COUNT) {
        PackagePath *entry = package_join_utf8(stdlib_root, p->manifest.name);
        if (!entry)
            return NULL;
        p->standard_entry = package_path_equal(entry, root);
        free(entry);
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
            PackagePath *rel = package_path_from_utf8(spec.path);
            PackagePath *dep_path = rel && package_relative_path(rel) ? package_join(root, rel) : NULL;
            free(rel);
            if (!dep_path) {
                fprintf(stderr, "%s: dependency %s must have a relative path\n",
                        p->manifest_path, sorted[i].name);
                free(sorted);
                return NULL;
            }
            Package *dep = package_load(g, dep_path, stdlib_root);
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

Package *package_prepare_build(Graph *graph, const PackagePath *root, int update,
                               int targeted_update, int locked) {
    Package *package = package_load(graph, root, NULL);
    if (!package)
        return NULL;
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

const char *package_readiness(void *context, const void *owner, const char *module) {
    Graph *graph = context;
    for (Package *p = graph->packages; p; p = p->next)
        if (p == owner && !strcmp(module, p->manifest.name)) return p->manifest.readiness;
    return NULL;
}

int package_load_source(void *context, const void *owner, const char *module, const char **source,
                        Vo4MarkLinked mark_linked, void *binding) {
    Graph *graph = context;
    for (Package *p = graph->packages; p; p = p->next) {
        if (p != owner || p->manifest.native_sources.type == TOML_UNKNOWN || strcmp(module, p->manifest.name)) continue;
        if (!p->native_source)
            p->native_source = package_read_native_sources(p, graph->target);
        *source = p->native_source;
        if (!*source || !**source) return 0;
        toml_datum_t linked = p->manifest.native_linked_symbols;
        if (linked.type == TOML_ARRAY)
            for (int i = 0; i < linked.u.arr.size; ++i)
                mark_linked(binding, linked.u.arr.elem[i].u.str.ptr);
        return 1;
    }
    return 1;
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
        free(p->native_source);
        free(p->deps);
        vo4_free_manifest(&p->manifest);
        free(p->manifest_path);
        free(p->src);
        free(p->root);
        free(p);
    }
    memset(g->providers, 0, sizeof g->providers);
}

