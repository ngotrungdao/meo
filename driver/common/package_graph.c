#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"
#include "../host/package_digest.h"

static int verify_package_inputs(Package *package, void *context,
    const char *(*overlay)(void *, const char *), uint64_t *budget,
    char *error, size_t capacity) {
    toml_datum_t inputs = package->manifest.verified_inputs;
    if (inputs.type == TOML_UNKNOWN) return 1;
    for (int i = 0; i < inputs.u.tab.size; ++i) {
        const char *relative = inputs.u.tab.key[i];
        PackagePath *joined = package_join_utf8(package->native_root, relative);
        PackagePath *path = joined ? package_canonical(joined, 0) : NULL;
        free(joined);
        char digest[65];
        int ok = path && package_inside(package->native_root, path) && package_digest_file(path, digest, budget) &&
                 !memcmp(digest, inputs.u.tab.value[i].u.str.ptr, 64);
        char *display = path ? package_path_to_utf8(path) : NULL;
        if (ok && overlay) {
            const char *text = display ? overlay(context, display) : NULL;
            if (text) ok = package_digest_bytes(text, strlen(text), digest) && !memcmp(digest, inputs.u.tab.value[i].u.str.ptr, 64);
        }
        if (!ok && error && capacity)
            snprintf(error, capacity, "%s: verified input changed, inaccessible or outside its declared root: %s", package->manifest_path, relative);
        free(display);free(path);
        if (!ok) return 0;
    }
    return 1;
}

#include "package_materialized.h"

int package_verify_inputs(Graph *graph, void *context,
    const char *(*overlay)(void *, const char *), char *error, size_t capacity) {
    if (error && capacity) error[0] = 0;
    uint64_t budget = 536870912;
    unsigned count = 0;
    for (Package *package = graph->packages; package; package = package->next) {
        if (!graph->package_transaction_update && !package->next && package_pending_transaction(package->native_root)) {
            if (error && capacity) snprintf(error, capacity, "%s: package transaction pending; run meo package get", package->manifest_path);return 0;
        }
        unsigned added = package->manifest.verified_inputs.type == TOML_TABLE ? (unsigned)package->manifest.verified_inputs.u.tab.size : 0;
        if (added > 4096 - count) {
            if (error && capacity) snprintf(error, capacity, "verified input count limit");
            return 0;
        }
        count += added;
        if (!verify_package_inputs(package, context, overlay, &budget, error, capacity)) return 0;
    }
    return materialized_verify(graph, context, overlay, error, capacity);
}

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

static void free_module_files(MeoSource *files, size_t count) {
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
    return strcmp(((const MeoSource *)a)->path, ((const MeoSource *)b)->path);
}

int package_load_module(void *context, const void *owner, const char *name,
                        const MeoSource **files, size_t *count) {
    Graph *graph = context;
    const Package *p = owner;
    ModuleDir *m = find_module_dir(p, name);
    if (!m) return 0;
    if (!m->files) {
        MeoSource *loaded = calloc(m->count, sizeof(*loaded));
        if (!loaded) return 0;
        for (size_t i = 0; i < m->count; ++i) {
            loaded[i].path = package_path_to_utf8(m->paths[i]);
            loaded[i].text = package_read_inside(p->src, m->paths[i], NULL);
            if (!loaded[i].path || !loaded[i].text || !materialized_text(graph, m->paths[i], loaded[i].text)) {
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

static size_t provider_slot(const Graph *g, const char *name) {
    if (!g->provider_count) return 0;
    toml_datum_t entries = toml_get(g->catalog.toptab, "providers");
    for (size_t i = 0; i < g->provider_count; ++i)
        if (!strcmp(entries.u.tab.key[i], name)) return i;
    return g->provider_count;
}

static int catalog_string(toml_datum_t value, const char *expected) {
    return value.type == TOML_STRING && (size_t)value.u.str.len == strlen(expected) &&
           !strcmp(value.u.str.ptr, expected);
}

/* Names are canonical lowercase directory leaves, never paths. New public
   entries can be installed without changing the embedded host snapshot. */
static int load_catalog(Graph *g) {
    if (g->provider_count) return 1;
    if (!g->stdlib_root) {
        PackagePath *path = package_stdlib_path();
        g->stdlib_root = path ? package_canonical(path, 1) : NULL;
        free(path);
        if (!g->stdlib_root) return 0;
    }
    PackagePath *path = package_join_utf8(g->stdlib_root, "providers.toml");
    int length = 0;
    char *source = path ? package_read_inside(g->stdlib_root, path, &length) : NULL;
    free(path);
    if (!source) return 0;
    toml_result_t doc = toml_parse(source, length);
    free(source);
    if (!doc.ok) { toml_free(doc); return 0; }
    toml_datum_t root = doc.toptab, entries = toml_get(root, "providers");
    toml_datum_t version = toml_get(root, "version"), revision = toml_get(root, "stdlib_revision");
    int valid = root.u.tab.size == 5 && version.type == TOML_INT64 && version.u.int64 == 1 &&
        revision.type == TOML_INT64 && revision.u.int64 == MEO_STDLIB_REVISION &&
        catalog_string(toml_get(root, "defaults"), standard_defaults) &&
        catalog_string(toml_get(root, "conversions"), standard_conversions) &&
        entries.type == TOML_TABLE && entries.u.tab.size > 0 &&
        toml_get(entries, standard_defaults).type == TOML_STRING &&
        toml_get(entries, standard_conversions).type == TOML_STRING;
    for (int i = 0; valid && i < entries.u.tab.size; ++i) {
        const char *leaf = entries.u.tab.key[i];
        size_t n = strlen(leaf);
        valid = n && n <= 128 && *leaf >= 'a' && *leaf <= 'z' &&
            strspn(leaf, "abcdefghijklmnopqrstuvwxyz0123456789_") == n &&
            strcmp(leaf, "std") && strcmp(leaf, "builtin") &&
            catalog_string(entries.u.tab.value[i], standard_feature_gate(leaf));
    }
    if (!valid || (size_t)entries.u.tab.size > SIZE_MAX / sizeof *g->providers ||
        !(g->providers = calloc((size_t)entries.u.tab.size, sizeof *g->providers))) {
        toml_free(doc);
        return 0;
    }
    g->catalog = doc;
    g->provider_count = (size_t)entries.u.tab.size;
    return 1;
}

/* Standard providers are outside application locks and ordinary lookup. */
static Package *resolve_standard(Graph *g, const char *name) {
    if (!load_catalog(g)) {
        fputs("missing or invalid standard provider catalog\n", stderr);
        return NULL;
    }
    size_t id = provider_slot(g, name);
    if (id == g->provider_count) {
        fprintf(stderr, "unknown standard module 'std.%s'\n", name);
        return NULL;
    }
    if (g->providers[id]) return g->providers[id];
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
    if (!p->standard_entry) {
        fprintf(stderr, "%s: noncanonical standard package path\n", p->manifest_path);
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

/* One validated index per build graph. Only the requested source units
   are read, and every role sharing a unit borrows the same bytes. */
static int load_binding_index(Graph *g) {
    PackagePath *index_path = package_join_utf8(g->stdlib_root, "default-bindings.toml");
    int length = 0;
    char *index_text = index_path ? package_read_inside(g->stdlib_root, index_path, &length) : NULL;
    free(index_path);
    if (!index_text) {
        fputs("cannot read standard default binding index\n", stderr);
        return 0;
    }
    toml_result_t document = toml_parse(index_text, length);
    free(index_text);
    toml_datum_t root = document.toptab;
    toml_datum_t version = toml_get(root, "version");
    toml_datum_t revision = toml_get(root, "stdlib_revision");
    toml_datum_t defaults = toml_get(root, "default");
    toml_datum_t strings = toml_get(defaults, "string");
    static const char *const root_keys[] = {"version", "stdlib_revision", "default", "source", "append", "template", "string_list"};
    static const char *const scalar_keys[] = {
        "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64",
        "float32", "float64", "bool", "char4"
    };
    toml_datum_t append = toml_get(root, "append");
    static const char *const template_keys[] = {"start", "literal", "text", "null", "finish"};
    toml_datum_t operations = toml_get(root, "template");
    toml_datum_t lists = toml_get(root, "string_list");
    static const char *const default_keys[] = {"string"};
    toml_datum_t sources = toml_get(root, "source");
    toml_datum_t files = toml_get(sources, "string");
    int valid = document.ok && binding_table_keys(root, root_keys, 7) &&
                lists.type == TOML_TABLE && lists.u.tab.size == 1 &&
                binding_table_keys(operations, template_keys, sizeof template_keys / sizeof *template_keys) &&
                binding_table_keys(append, scalar_keys, sizeof scalar_keys / sizeof *scalar_keys) &&
                binding_table_keys(sources, default_keys, 1) && files.type == TOML_TABLE &&
                binding_table_keys(defaults, default_keys, 1) &&
                strings.type == TOML_TABLE &&
                version.type == TOML_INT64 && version.u.int64 == 1 &&
                revision.type == TOML_INT64 && revision.u.int64 == MEO_STDLIB_REVISION;
    const int provider_length = 4 + (int)strlen(standard_defaults);
    const int prefix = provider_length + 1;
    if (valid)
        for (int i = 0; i < strings.u.tab.size; ++i) {
            toml_datum_t value = strings.u.tab.value[i];
            if (value.type != TOML_STRING || value.u.str.len != provider_length ||
                memcmp(value.u.str.ptr, "std.", 4) ||
                memcmp(value.u.str.ptr + 4, standard_defaults, provider_length - 4)) valid = 0;
        }
    /* Several declarations may share a source unit and private externs. */
    for (int i = 0; valid && i < files.u.tab.size; ++i) {
        toml_datum_t file = files.u.tab.value[i];
        const char *key = files.u.tab.key[i];
        if (toml_get(strings, key).type != TOML_STRING || file.type != TOML_STRING ||
            file.u.str.len < 1 || file.u.str.len > 128) { valid = 0; break; }
        for (int j = 0; j < file.u.str.len; ++j) {
            char ch = file.u.str.ptr[j];
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (j && ch >= '0' && ch <= '9') || ch == '_')) valid = 0;
        }
    }
    /* Sink units are private. Validate all tables and their common namespace
       before opening any declaration. */
    const toml_datum_t tables[] = {append, operations, lists};
    for (size_t group = 0; valid && group < sizeof tables / sizeof *tables; ++group) {
        toml_datum_t table = tables[group];
        for (int slot = 0; valid && slot < table.u.tab.size; ++slot) {
            toml_datum_t value = table.u.tab.value[slot];
            if (value.type != TOML_STRING || value.u.str.len <= prefix || value.u.str.len > prefix + 128 ||
                memcmp(value.u.str.ptr, "std.", 4) ||
                memcmp(value.u.str.ptr + 4, standard_defaults, provider_length - 4) ||
                value.u.str.ptr[provider_length] != '.') { valid = 0; break; }
            for (int j = prefix; j < value.u.str.len; ++j) {
                char ch = value.u.str.ptr[j];
                if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (j > prefix && ch >= '0' && ch <= '9') || ch == '_')) valid = 0;
            }
            /* Several roles may share a private source. Never let an indexed
               public wrapper share the unit parsed during late lowering. */
            for (int j = 0; valid && j < files.u.tab.size; ++j)
                if (!strcmp(value.u.str.ptr + prefix, files.u.tab.value[j].u.str.ptr)) valid = 0;
        }
    }
    if (!valid) {
        toml_free(document);
        return 0;
    }
    g->binding_index = document;
    return 1;
}

/* The default index names a canonical provider, never an import alias or a
   private dependency. Read it only when a default binding is requested. */
int package_load_default_binding(void *context, const char *receiver, const char *method,
                                 MeoSource *source, const void **owner) {
    Graph *g = context;
    int template_op = !strcmp(receiver, "template");
    int list_op = !strcmp(receiver, "string_list");
    int scalar = !list_op && !template_op && strcmp(receiver, "string") != 0;
    if (scalar && strcmp(method, "toString")) return 0;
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
        if (!g->stdlib_root) return -2; /* Resolver-free compatibility declaration. */
    }
    if (!g->binding_index.ok && !load_binding_index(g)) {
        fprintf(stderr, "invalid standard default binding index for %s.%s\n", receiver, method);
        return -1;
    }
    toml_datum_t root = g->binding_index.toptab;
    const char *stem = method;
    if (list_op || template_op || scalar) {
        const char *table = list_op ? "string_list" : template_op ? "template" : "append";
        toml_datum_t value = toml_get(toml_get(root, table), scalar ? receiver : method);
        if (value.type != TOML_STRING) return 0;
        stem = value.u.str.ptr + sizeof("std.") + strlen(standard_defaults);
    } else {
        toml_datum_t strings = toml_get(toml_get(root, "default"), "string");
        if (toml_get(strings, method).type != TOML_STRING) return 0;
        toml_datum_t files = toml_get(toml_get(root, "source"), "string");
        toml_datum_t file = toml_get(files, method);
        if (file.type == TOML_STRING) stem = file.u.str.ptr;
    }
    Package *p = resolve_standard(g, standard_defaults);
    if (!p) return -1;
    /* Explicit imports already own validated, sorted source bytes for
       this graph. Use the same unit for an implicit call in this build. */
    ModuleDir *module = find_module_dir(p, standard_defaults);
    if (module && module->files) {
        size_t length = strlen(stem);
        for (size_t i = 0; i < module->count; ++i) {
            const char *path = module->files[i].path;
            const char *base = strrchr(path, '/');
#ifdef _WIN32
            const char *back = strrchr(path, '\\');
            if (back && (!base || back > base)) base = back;
#endif
            base = base ? base + 1 : path;
            if (!strncmp(base, stem, length) && !strcmp(base + length, ".meo")) {
                *source = module->files[i];
                *owner = p;
                return 1;
            }
        }
    }
    DefaultSource *binding = p->bindings;
    while (binding && strcmp(binding->name, stem)) binding = binding->next;
    if (!binding) {
        binding = calloc(1, sizeof(*binding));
        if (!binding) return -1;
        size_t stem_length = strlen(stem);
        binding->name = malloc(stem_length + 1);
        if (!binding->name) { free(binding); return -1; }
        memcpy(binding->name, stem, stem_length + 1);
        binding->next = p->bindings;
        p->bindings = binding;
        char *filename = malloc(stem_length + sizeof(".meo"));
        if (!filename) return -1;
        memcpy(filename, stem, stem_length);
        memcpy(filename + stem_length, ".meo", sizeof(".meo"));
        PackagePath *folder = package_join_utf8(p->src, standard_defaults);
        PackagePath *path = folder ? package_join_utf8(folder, filename) : NULL;
        free(filename);
        free(folder);
        binding->path = path ? package_path_to_utf8(path) : NULL;
        binding->text = path ? package_read_inside(p->src, path, NULL) : NULL;
        free(path);
        if (!binding->path || !binding->text) {
            fprintf(stderr, "cannot read std.%s %s declaration\n", standard_defaults, stem);
            return -1;
        }
    }
    *source = (MeoSource){binding->path, binding->text};
    *owner = p;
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
        Graph *graph = context;
        if (from->import_count >= graph->provider_count) return NULL;
        if (!from->imports) {
            from->imports = calloc(graph->provider_count, sizeof *from->imports);
            if (!from->imports) return NULL;
        }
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
    if (!g->project_root && !stdlib_root) g->project_root = package_canonical(root, 1);
    p->root = root;
    p->native_root = root;
    p->standard = !!stdlib_root;
    p->lock_id = SIZE_MAX;
    p->native_index = SIZE_MAX;
    p->loading = 1;
    p->next = g->packages;
    g->packages = p;
    PackagePath *manifest_file = package_join_utf8(root, "meo.toml");
    PackagePath *src = package_join_utf8(root, "src");
    p->manifest_path = manifest_file ? package_path_to_utf8(manifest_file) : NULL;
    p->src = src ? package_canonical(src, 1) : NULL;
    int length = 0;
    char *text = NULL;
    if (manifest_file && p->manifest_path && (p->src || !stdlib_root)) {
        if (!stdlib_root)
            text = package_read_file(manifest_file, &length);
        else if (package_inside(root, p->src))
            text = package_read_inside(root, manifest_file, &length);
    }
    free(src);
    if (!text) {
        free(manifest_file);
        fprintf(stderr, "%s: %s\n", p->manifest_path ? p->manifest_path : "<package>",
                stdlib_root ? "standard package requires a local manifest and src directory" :
                              "cannot read manifest or access src directory");
        return NULL;
    }
    int ok = materialized_text(g, manifest_file, text);
    if (ok) ok = meo_parse_manifest(&p->manifest, p->manifest_path, text, length);
    free(text); free(manifest_file);
    if (!ok)
        return NULL;
    if (p->manifest.source_directory) {
        if (stdlib_root) {
            fprintf(stderr, "%s: standard packages cannot redirect source_directory\n", p->manifest_path);
            return NULL;
        }
        PackagePath *selected = package_join_utf8(root, p->manifest.source_directory);
        PackagePath *canonical = selected ? package_canonical(selected, 1) : NULL;
        free(selected);
        if (!canonical) {
            fprintf(stderr, "%s: cannot access package.source_directory\n", p->manifest_path);
            return NULL;
        }
        free(p->src);
        p->src = canonical;
    }
    if (!p->src) {
        fprintf(stderr, "%s: cannot access package source directory\n", p->manifest_path);
        return NULL;
    }
    if (p->manifest.native_directory) {
        if (stdlib_root) {
            fprintf(stderr, "%s: standard packages cannot redirect native_directory\n", p->manifest_path);
            return NULL;
        }
        PackagePath *selected_native = package_join_utf8(root, p->manifest.native_directory);
        PackagePath *native_root = selected_native ? package_canonical(selected_native, 1) : NULL;
        free(selected_native);
        if (!native_root) {
            fprintf(stderr, "%s: cannot access package.native_directory\n", p->manifest_path);
            return NULL;
        }
        p->native_root = native_root;
    }
    if (!materialized_confinement(g, root, p->src, p->manifest_path) ||
        !materialized_confinement(g, root, p->native_root, p->manifest_path)) return NULL;
    if (!p->next && !g->package_transaction_update && package_pending_transaction(p->native_root)) {
        fprintf(stderr, "%s: package transaction pending; run meo package get to recover\n", p->manifest_path);return NULL;
    }
    if (!p->next) g->verification_budget = 536870912;
    unsigned verified_count = p->manifest.verified_inputs.type == TOML_TABLE ? (unsigned)p->manifest.verified_inputs.u.tab.size : 0;
    if (verified_count > 4096 - g->verified_input_count) {
        snprintf(g->input_error, sizeof g->input_error, "verified input count limit");
        fputs("verified input count limit\n", stderr);
        return NULL;
    }
    g->verified_input_count += verified_count;
    if (!verify_package_inputs(p, NULL, NULL, &g->verification_budget, g->input_error, sizeof g->input_error)) {
        fprintf(stderr, "%s\n", g->input_error);
        return NULL;
    }
    if (!meo_valid_module_name(p->manifest.name)) {
        fprintf(stderr, "%s: invalid package name '%s'\n", p->manifest_path, p->manifest.name);
        return NULL;
    }
    if (stdlib_root && strcmp(p->manifest.kind, "library")) {
        fprintf(stderr, "%s: standard packages must be source libraries\n", p->manifest_path);
        return NULL;
    }
    if (stdlib_root && p->manifest.stdlib_revision != MEO_STDLIB_REVISION) {
        if (p->manifest.stdlib_revision)
            fprintf(stderr, "%s: incompatible standard library revision %lld", p->manifest_path,
                    (long long)p->manifest.stdlib_revision);
        else
            fprintf(stderr, "%s: missing package.stdlib_revision", p->manifest_path);
        fprintf(stderr, ", compiler requires revision %d. Install the matching stdlib directory.\n",
                MEO_STDLIB_REVISION);
        return NULL;
    }
    /* A helper or a nested library with the same name is still ordinary. */
    if (stdlib_root && provider_slot(g, p->manifest.name) < g->provider_count) {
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
            MeoDependency spec;
            if (!meo_parse_dependency(&spec, d, p->manifest_path, sorted[i].name)) {
                free(sorted);
                return NULL;
            }
            PackagePath *dep_path = NULL;
            if (spec.git) {
                dep_path = materialized_dependency(g, &spec, sorted[i].name, p->manifest_path);
                if (!dep_path) {free(sorted);return NULL;}
            } else {
                PackagePath *rel = package_path_from_utf8(spec.path);
                dep_path = rel && package_relative_path(rel) ? package_join(root, rel) : NULL;
                free(rel);
            }
            if (!dep_path) {
                fprintf(stderr, "%s: dependency %s must have a relative path\n",
                        p->manifest_path, sorted[i].name);
                free(sorted);
                return NULL;
            }
            if (!spec.git && !materialized_confinement(g, root, dep_path, p->manifest_path)) {
                free(dep_path);free(sorted);return NULL;
            }
            Package *dep = package_load(g, dep_path, stdlib_root);
            free(dep_path);
            if (!dep) {
                free(sorted);
                return NULL;
            }
            if (strcmp(sorted[i].name, dep->manifest.name) ||
                !meo_package_kind_is_dependency(dep->manifest.kind)) {
                fprintf(stderr, "%s: dependency %s must match a library or source package name\n",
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
    graph->package_transaction_update = update;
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

const void *package_inline_provider(const void *owner, const char *symbol, const char **name) {
    const Package *p = owner;
    for (size_t i = 0; p && i <= p->dep_count; ++i) {
        const Package *candidate = i ? p->deps[i - 1] : p;
        if (candidate && binding_native_declared(candidate, symbol)) {
            *name = candidate->manifest.name;
            return candidate;
        }
    }
    return NULL;
}

int package_load_source(void *context, const void *owner, const char *module, const char **source,
                        MeoMarkLinked mark_linked, void *binding, MeoUsesSymbol uses) {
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
    while (g->materialized) {
        MaterializedSource *source = g->materialized; g->materialized = source->next;
        free(source->root);free(source);
    }
    toml_free(g->source_lock);
    g->source_lock = (toml_result_t){0};
    free(g->source_lock_path);g->source_lock_path = NULL;
    free(g->project_root);g->project_root = NULL;
    free(g->source_base);g->source_base = NULL;
    if (g->binding_index.ok) {
        toml_free(g->binding_index);
        g->binding_index = (toml_result_t){0};
    }
    while (g->packages) {
        Package *p = g->packages;
        g->packages = p->next;
        while (p->modules) {
            ModuleDir *m = p->modules;
            p->modules = m->next;
            free_module_dir(m);
        }
        free(p->native_source);
        free(p->prepared_source);
        while (p->bindings) {
            DefaultSource *binding = p->bindings;
            p->bindings = binding->next;
            free(binding->name);
            free(binding->path);
            free(binding->text);
            free(binding);
        }
        free(p->imports);
        free(p->deps);
        meo_free_manifest(&p->manifest);
        free(p->manifest_path);
        free(p->src);
        if (p->native_root != p->root) free(p->native_root);
        free(p->root);
        free(p);
    }
    free(g->stdlib_root);
    g->stdlib_root = NULL;
    free(g->providers);
    g->providers = NULL;
    g->provider_count = 0;
    if (g->catalog.ok) toml_free(g->catalog);
    g->catalog = (toml_result_t){0};
}

