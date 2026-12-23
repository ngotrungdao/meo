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

static ModuleDir *find_module_dir(const Package *p, const char *name) {
    for (ModuleDir *m = p->modules; m; m = m->next)
        if (!strcmp(m->name, name))
            return m;
    return NULL;
}

static void free_source_paths(ModuleDir *m) {
    if (!m->paths) return;
    for (size_t i = 0; i < m->count; ++i) free(m->paths[i]);
    free(m->paths);
    m->paths = NULL;
}

static void free_module_files(Vo4Source *files, size_t count) {
    if (!files) return;
    for (size_t i = 0; i < count; ++i) {
        free((void *)files[i].path);
        free((void *)files[i].text);
    }
    free(files);
}

static void free_module_dir(ModuleDir *m) {
    free_source_paths(m);
    free_module_files(m->files, m->count);
    free(m->name);
    free(m);
}

/* Snapshot names once. Only a requested module opens its sources. */
int package_add_source(ModuleDir *m, const PackagePath *dir, const PackagePath *name) {
    if (m->count == m->capacity) {
        if (m->capacity > SIZE_MAX / 2 / sizeof(*m->paths)) return 0;
        size_t capacity = m->capacity ? m->capacity * 2 : 4;
        PackagePath **paths = realloc(m->paths, capacity * sizeof(*paths));
        if (!paths) return 0;
        m->paths = paths;
        m->capacity = capacity;
    }
    PackagePath *path = package_join(dir, name);
    if (!path) return 0;
    m->paths[m->count++] = path;
    return 1;
}

int package_discover_directory(Package *p, const PackagePath *name) {
    ModuleDir *m = calloc(1, sizeof(*m));
    if (!m) return 0;
    PackagePath *dir = package_join(p->src, name);
    int ok = dir && package_list_sources(m, dir);
    free(dir);
    if (!ok || !m->count || !(m->name = package_path_to_utf8(name))) {
        int empty = ok && !m->count;
        free_module_dir(m);
        return empty;
    }
    ModuleDir **slot = &p->modules;
    while (*slot && strcmp((*slot)->name, m->name) < 0)
        slot = &(*slot)->next;
    m->next = *slot;
    *slot = m;
    return 1;
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(((const Vo4Source *)a)->path, ((const Vo4Source *)b)->path);
}

int package_load_module(void *context, const void *owner, const char *name,
                        const Vo4Source **files, size_t *count) {
    (void)context;
    const Package *p = owner;
    ModuleDir *m = find_module_dir(p, name);
    if (!m) return 0;
    if (!m->files) {
        Vo4Source *loaded = calloc(m->count, sizeof(*loaded));
        if (!loaded) return 0;
        for (size_t i = 0; i < m->count; ++i) {
            loaded[i].path = package_path_to_utf8(m->paths[i]);
            loaded[i].text = package_read_inside(p->src, m->paths[i], NULL);
            if (!loaded[i].path || !loaded[i].text) {
                fprintf(stderr, "%s: source in module %s is inaccessible or escapes src\n",
                        p->manifest_path, name);
                free_module_files(loaded, i + 1);
                return 0;
            }
        }
        qsort(loaded, m->count, sizeof(*loaded), compare_sources);
        free_source_paths(m);
        m->files = loaded;
    }
    *files = m->files;
    *count = m->count;
    return 1;
}

/* Standard providers live in the build graph for cleanup, outside the
   consumer dependency edges and the application lockfile. */
static Package *resolve_standard(Graph *g, const char *name) {
    StandardPackage id = standard_package_named(name);
    if (id == STD_PACKAGE_COUNT)
        return NULL;
    if (g->providers[id])
        return g->providers[id];
    if (!g->stdlib_root) {
        PackagePath *path = package_stdlib_path();
        g->stdlib_root = path ? package_canonical(path, 1) : NULL;
        free(path);
        if (!g->stdlib_root) return NULL;
    }
    /* A declared dependency may already be the canonical catalog entry. */
    Package *p = g->packages;
    while (p && !(p->standard_entry && !p->loading && !strcmp(p->manifest.name, name)))
        p = p->next;
    if (!p) {
        PackagePath *dir = package_join_utf8(g->stdlib_root, name);
        p = dir ? package_load(g, dir, g->stdlib_root) : NULL;
        free(dir);
    }
    if (!p || !package_check_collisions(g))
        return NULL;
    if (strcmp(p->manifest.name, name) || !find_module_dir(p, name)) {
        fprintf(stderr, "%s: expected standard package and entry module '%s'\n", p->manifest_path, name);
        return NULL;
    }
    g->providers[id] = p;
    return p;
}

static int binding_table_keys(toml_datum_t table, const char *const *names, size_t count) {
    if (table.type != TOML_TABLE || table.u.tab.size != (int)count) return 0;
    for (int i = 0; i < table.u.tab.size; ++i) {
        int found = 0;
        for (size_t j = 0; j < count; ++j)
            if (!strcmp(table.u.tab.key[i], names[j])) found = 1;
        if (!found) return 0;
    }
    return 1;
}

static int binding_native_declared(const Package *p, const char *name) {
    toml_datum_t select = p->manifest.native_select;
    if (select.type != TOML_TABLE) return 0;
    for (int i = 0; i < select.u.tab.size; ++i) {
        toml_datum_t symbols = select.u.tab.value[i];
        if (symbols.type != TOML_ARRAY) continue;
        for (int j = 0; j < symbols.u.arr.size; ++j) {
            toml_datum_t symbol = symbols.u.arr.elem[j];
            if (symbol.type == TOML_STRING && !strcmp(symbol.u.str.ptr, name)) return 1;
        }
    }
    return 0;
}

/* The pilot index names a canonical provider, never an import alias or a
   private dependency. Read it only when a default binding is requested. */
int package_load_default_binding(void *context, const char *receiver, const char *method,
                                 Vo4Source *source, const void **owner, const char **runtime) {
    Graph *g = context;
    if (strcmp(receiver, "string")) return 0;
    size_t method_length = strlen(method);
    if (!method_length || method_length > 128) return 0;
    for (size_t i = 0; i < method_length; ++i)
        if (!((method[i] >= 'a' && method[i] <= 'z') ||
              (method[i] >= 'A' && method[i] <= 'Z') ||
              (i && method[i] >= '0' && method[i] <= '9') || method[i] == '_')) return 0;
    if (!g->stdlib_root) {
        PackagePath *path = package_stdlib_path();
        g->stdlib_root = path ? package_canonical(path, 1) : NULL;
        free(path);
        if (!g->stdlib_root) return 0;
    }
    PackagePath *index_path = package_join_utf8(g->stdlib_root, "default-bindings.toml");
    int length = 0;
    char *index_text = index_path ? package_read_inside(g->stdlib_root, index_path, &length) : NULL;
    free(index_path);
    if (!index_text) {
        fputs("cannot read standard default binding index\n", stderr);
        return -1;
    }
    toml_result_t document = toml_parse(index_text, length);
    free(index_text);
    toml_datum_t root = document.toptab;
    toml_datum_t version = toml_get(root, "version");
    toml_datum_t revision = toml_get(root, "stdlib_revision");
    toml_datum_t defaults = toml_get(root, "default");
    toml_datum_t strings = toml_get(defaults, "string");
    toml_datum_t native = toml_get(root, "native");
    toml_datum_t native_strings = toml_get(native, "string");
    toml_datum_t helper = toml_get(native_strings, method);
    toml_datum_t provider = toml_get(strings, method);
    toml_datum_t contains = toml_get(strings, "contains");
    toml_datum_t trim = toml_get(strings, "trim");
    toml_datum_t trim_space = toml_get(strings, "trimSpace");
    static const char *const root_keys[] = {"version", "stdlib_revision", "default", "native"};
    static const char *const default_keys[] = {"string"};
    static const char *const native_keys[] = {"string"};
    static const char *const helper_keys[] = {"contains", "trim", "trimSpace"};
    int valid = document.ok && binding_table_keys(root, root_keys, 4) &&
                binding_table_keys(defaults, default_keys, 1) &&
                strings.type == TOML_TABLE &&
                binding_table_keys(native, native_keys, 1) &&
                binding_table_keys(native_strings, helper_keys, 3) &&
                version.type == TOML_INT64 && version.u.int64 == 1 &&
                revision.type == TOML_INT64 && revision.u.int64 == VO4_STDLIB_REVISION &&
                contains.type == TOML_STRING && contains.u.str.len == 8 &&
                !memcmp(contains.u.str.ptr, "std.text", 8) &&
                trim.type == TOML_STRING && trim.u.str.len == 8 &&
                !memcmp(trim.u.str.ptr, "std.text", 8) &&
                trim_space.type == TOML_STRING && trim_space.u.str.len == 8 &&
                !memcmp(trim_space.u.str.ptr, "std.text", 8);
    if (valid)
        for (int i = 0; i < strings.u.tab.size; ++i) {
            toml_datum_t value = strings.u.tab.value[i];
            if (value.type != TOML_STRING || value.u.str.len != 8 ||
                memcmp(value.u.str.ptr, "std.text", 8)) valid = 0;
        }
    int found = provider.type == TOML_STRING;
    if (valid && (helper.type != TOML_UNKNOWN && helper.type != TOML_STRING)) valid = 0;
    if (valid && helper.type == TOML_STRING && !helper.u.str.len) valid = 0;
    if (valid && helper.type == TOML_STRING)
        for (int i = 0; i < helper.u.str.len; ++i)
            if (!((helper.u.str.ptr[i] >= 'a' && helper.u.str.ptr[i] <= 'z') ||
                  (helper.u.str.ptr[i] >= 'A' && helper.u.str.ptr[i] <= 'Z') ||
                  (i && helper.u.str.ptr[i] >= '0' && helper.u.str.ptr[i] <= '9') ||
                  helper.u.str.ptr[i] == '_')) valid = 0;
    char *runtime_copy = NULL;
    if (valid && found && helper.type == TOML_STRING && helper.u.str.len) {
        runtime_copy = malloc((size_t)helper.u.str.len + 1);
        if (runtime_copy) memcpy(runtime_copy, helper.u.str.ptr, (size_t)helper.u.str.len + 1);
        else valid = 0;
    }
    toml_free(document);
    if (!valid) {
        free(runtime_copy);
        fputs("invalid standard default binding index for string.contains\n", stderr);
        return -1;
    }
    if (!found) { free(runtime_copy); return 0; }
    Package *p = resolve_standard(g, "text");
    if (!p) { free(runtime_copy); return -1; }
    if (runtime_copy && !binding_native_declared(p, runtime_copy)) {
        fprintf(stderr, "std.text method '%s' requires missing native helper '%s'\n",
                method, runtime_copy);
        free(runtime_copy);
        return -1;
    }
    DefaultSource *binding = p->bindings;
    while (binding && strcmp(binding->name, method)) binding = binding->next;
    if (binding) free(runtime_copy);
    if (!binding) {
        binding = calloc(1, sizeof(*binding));
        if (!binding) { free(runtime_copy); return -1; }
        binding->runtime = runtime_copy;
        binding->name = malloc(method_length + 1);
        if (!binding->name) { free(runtime_copy); free(binding); return -1; }
        memcpy(binding->name, method, method_length + 1);
        binding->next = p->bindings;
        p->bindings = binding;
        char *filename = malloc(method_length + sizeof(".vo4"));
        if (!filename) return -1;
        memcpy(filename, method, method_length);
        memcpy(filename + method_length, ".vo4", sizeof(".vo4"));
        PackagePath *folder = package_join_utf8(p->src, "text");
        PackagePath *path = folder ? package_join_utf8(folder, filename) : NULL;
        free(filename);
        free(folder);
        binding->path = path ? package_path_to_utf8(path) : NULL;
        binding->text = path ? package_read_inside(p->src, path, NULL) : NULL;
        free(path);
        if (!binding->path || !binding->text) {
            fprintf(stderr, "cannot read std.text %s declaration\n", method);
            return -1;
        }
    }
    *source = (Vo4Source){binding->path, binding->text};
    *owner = p;
    *runtime = binding->runtime;
    return 1;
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
        if (!find_module_dir(owner, name))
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
    int length = 0;
    char *text = NULL;
    if (manifest_file && p->manifest_path && p->src) {
        if (!stdlib_root)
            text = package_read_file(manifest_file, &length);
        else if (package_inside(root, p->src))
            text = package_read_inside(root, manifest_file, &length);
    }
    free(manifest_file);
    free(src);
    if (!text) {
        fprintf(stderr, "%s: %s\n", p->manifest_path ? p->manifest_path : "<package>",
                stdlib_root ? "standard package requires a local manifest and src directory" :
                              "cannot read manifest or access src directory");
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
                        Vo4MarkLinked mark_linked, void *binding, Vo4UsesSymbol uses) {
    Graph *graph = context;
    for (Package *p = graph->packages; p; p = p->next) {
        if (p != owner || p->manifest.native_sources.type == TOML_UNKNOWN || strcmp(module, p->manifest.name)) continue;
        /* A non-null marker identifies inline declarations during resolution.
           Only reachable providers need to assemble their conditional sources. */
        if (!uses && p->manifest.native_select.type == TOML_TABLE) {
            *source = "";
        } else {
            if (!p->native_source)
                p->native_source = package_read_native_sources(p, graph->target, uses, binding);
            *source = p->native_source;
            if (!*source || !**source) return 0;
        }
        toml_datum_t linked = p->manifest.native_linked_symbols;
        if (mark_linked && linked.type == TOML_ARRAY)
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
            free_module_dir(m);
        }
        free(p->native_source);
        while (p->bindings) {
            DefaultSource *binding = p->bindings;
            p->bindings = binding->next;
            free(binding->name);
            free(binding->path);
            free(binding->text);
            free(binding->runtime);
            free(binding);
        }
        free(p->deps);
        vo4_free_manifest(&p->manifest);
        free(p->manifest_path);
        free(p->src);
        free(p->root);
        free(p);
    }
    free(g->stdlib_root);
    g->stdlib_root = NULL;
    memset(g->providers, 0, sizeof g->providers);
}

