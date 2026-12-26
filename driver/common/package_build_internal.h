#ifndef MEO_PACKAGE_BUILD_INTERNAL_H
#define MEO_PACKAGE_BUILD_INTERNAL_H

#include "compiler.h"
#include "../../compiler/src/standard_packages.h"
#include "package_build.h"
#include "package_manifest.h"

#include "source_build.h"

typedef struct Package Package;
typedef struct ModuleDir ModuleDir;
typedef struct DefaultSource DefaultSource;
struct DefaultSource {
    char *name, *path, *text;
    DefaultSource *next;
};
struct ModuleDir {
    char *name;
    PackagePath **paths;
    MeoSource *files;
    size_t count, capacity;
    ModuleDir *next;
};
struct Package {
    PackagePath *root, *src;
    char *manifest_path;
    MeoManifest manifest;
    ModuleDir *modules;
    char *native_source;
    DefaultSource *bindings;
    Package **deps;
    size_t dep_count;
    /* Borrowed from Graph. These imports never enter ordinary lookup or locks. */
    Package **imports;
    size_t import_count;
    size_t lock_id;
    size_t native_index;
    int loading, standard, standard_entry, omit_native, use_units;
    MeoUsesSymbol uses_symbol;
    Package *next;
};
typedef struct {
    Package *packages;
    const char *target;
    Package **providers;
    size_t provider_count;
    toml_result_t catalog;
    PackagePath *stdlib_root;
    toml_result_t binding_index;
} Graph;
typedef struct {
    const PackagePath **headers, **libraries;
    size_t header_count, library_count;
    NativeUnits units;
} NativePaths;

/* Keep declared dependency order, then first-use order for standard imports. */
static inline Package *package_native_dependency(Package *p, size_t index) {
    if (index < p->dep_count)
        return p->deps[index];
    index -= p->dep_count;
    return index < p->import_count ? p->imports[index] : NULL;
}

static inline void package_select_native_paths(Graph *graph, const MeoSourceBuild *build) {
    if (build->needs_native)
        for (Package *p = graph->packages; p; p = p->next) {
            p->uses_symbol = build->uses_symbol;
            p->omit_native = !build->needs_native(p);
            p->use_units = p->manifest.native_units.type == TOML_ARRAY &&
                           build->needs_units && build->needs_units(p);
        }
}

typedef struct PackageBuild PackageBuild;
struct MeoPackageBuildOverride {
    const char *entry;
    const MeoSource *extra_sources;
    size_t extra_source_count;
    const char *output_name;
    int allow_non_entry_main;
    MeoBuildProfile profile;
};
int package_test_plan(MeoPackagePlan *plan, const struct MeoPackageBuildOverride *override);
struct PackageBuild {
    Graph *graph;
    Package *package;
    NativePaths *paths;
    FILE *generated, *declarations, *symbols, *library_header;
    FILE *debug_map;
    const char *generated_source_path;
    MeoValidateNative validate_native;
    void *native_context;
    unsigned disabled_features;
    int allow_non_entry_main;
    const MeoSource *extra_sources;
    size_t extra_source_count;
    void *host;
    int (*prepare)(PackageBuild *);
    int (*finish)(PackageBuild *);
};

PackagePath *package_join(const PackagePath *a, const PackagePath *b);
PackagePath *package_join_utf8(const PackagePath *a, const char *b);
PackagePath *package_path_from_utf8(const char *s);
char *package_path_to_utf8(const PackagePath *s);
int package_path_equal(const PackagePath *a, const PackagePath *b);
#ifdef _WIN32
wchar_t *package_wide(const char *s);
char *package_utf8(const wchar_t *s);
#endif
PackagePath *package_canonical(const PackagePath *path, int directory);
int package_inside(const PackagePath *root, const PackagePath *path);
int package_replace_source(const PackagePath *path, const char *before, const char *after);
char *package_read_file(const PackagePath *path, int *length);
int package_relative_path(const PackagePath *path);

int package_discover_modules(Package *package);
int package_discover_directory(Package *package, const PackagePath *name);
int package_list_sources(ModuleDir *module, const PackagePath *dir);
int package_add_source(ModuleDir *module, const PackagePath *dir, const PackagePath *name);
char *package_read_inside(const PackagePath *root, const PackagePath *path, int *length);
PackagePath *package_stdlib_path(void);
int package_check_collisions(Graph *graph);
Package *package_prepare_build(Graph *graph, const PackagePath *root, int update,
                               int targeted_update, int locked);
int package_run_build(PackageBuild *build);
void package_free_graph(Graph *graph);
const void *package_resolve_module(void *context, const void *requester, const char *name);
const char *package_readiness(void *, const void *, const char *);
const void *package_inline_provider(const void *owner, const char *symbol, const char **name);
int package_load_source(void *context, const void *owner, const char *module, const char **source,
                        MeoMarkLinked mark_linked, void *binding, MeoUsesSymbol uses);
int package_load_default_binding(void *context, const char *receiver, const char *method,
                                 MeoSource *source, const void **owner);
int package_load_module(void *context, const void *owner, const char *name,
                        const MeoSource **files, size_t *count);
int package_entry_sources(Graph *graph, Package *package,
                          const MeoSource **files, size_t *count);
int package_write_local_lock(FILE *file, Graph *graph, Package *root);
int package_lock_equal(toml_datum_t a, toml_datum_t b);
int package_local_lock(Graph *graph, Package *root, int update, int locked);
char *package_read_native_sources(Package *p, const char *target, MeoUsesSymbol uses, void *binding);
int package_collect_native_paths(Graph *graph, Package *root, NativePaths *paths);
void package_free_native_paths(NativePaths *paths);
#endif
