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
    PackagePath *native_root; /* Borrows root unless explicitly redirected. */
    char *manifest_path;
    MeoManifest manifest;
    ModuleDir *modules;
    char *native_source, *prepared_source;
    DefaultSource *bindings;
    Package **deps;
    size_t dep_count;
    /* Borrowed from Graph. These imports never enter ordinary lookup or locks. */
    Package **imports;
    size_t import_count;
    size_t lock_id;
    size_t native_index;
    int loading, standard, standard_entry, omit_native, use_units, use_settings;
    MeoUsesSymbol uses_symbol;
    Package *next;
};
typedef enum { MEO_INLINE_ADAPTER, MEO_UNIT_IR, MEO_UNIT_DEBUG_IR, MEO_UNIT_LIBRARY_IR } NativeMode;
int package_preprocess_native(const PackagePath *, const PackagePath *, NativeUnits, size_t, size_t, NativeMode);
typedef struct MaterializedSource {
    PackagePath *root;
    toml_datum_t files;
    struct MaterializedSource *next;
} MaterializedSource;

typedef struct {
    PackagePath *project_root, *source_base;
    toml_result_t source_lock;
    char *source_lock_path;
    char source_lock_digest[65], source_lock_disk_digest[65];
    MaterializedSource *materialized;
    int package_transaction_update;
    Package *packages;
    const char *target;
    Package **providers;
    size_t provider_count;
    toml_result_t catalog;
    PackagePath *stdlib_root;
    toml_result_t binding_index;
    int (*preprocess)(const PackagePath *, const PackagePath *, NativeUnits, size_t, size_t, NativeMode);
    NativeMode unit_mode;
    uint64_t verification_budget;
    unsigned verified_input_count;
    char input_error[512];
} Graph;
int package_verify_inputs(Graph *graph, void *context,
    const char *(*overlay)(void *, const char *), char *error, size_t error_capacity);
typedef struct {
    const PackagePath **headers, **libraries;
    size_t header_count, library_count;
    NativeUnits units;
    /* Original canonical paths remain available for duplicate detection.
       Only staged entries distinct from the originals own a temporary file. */
    NativeUnits staged;
    NativeUnits wrapped_headers;
    /* Private diagnostic text survives compiler and graph teardown. */
    char *trace;
    size_t trace_length;
} NativePaths;

FILE *package_open_unit(PackagePath **path);
int package_remove_unit(PackagePath *path);

/* The compiler also has its own module identities. Resolve an opaque
   owner against this invocation's graph before reading a manifest. */
static inline int package_has_provider(void *context, const void *owner, int units) {
    Graph *graph = context;
    for (Package *p = graph->packages; p; p = p->next)
        if (p == owner)
            return units ? p->manifest.native_units.type == TOML_ARRAY :
                   p->manifest.native_headers.type == TOML_ARRAY ||
                   p->manifest.native_libraries.type == TOML_ARRAY;
    return 0;
}

static inline const char *package_prepared_source(void *context, const void *owner) {
    Graph *graph = context;
    for (Package *p = graph->packages; p; p = p->next)
        if (p == owner) return p->prepared_source;
    return NULL;
}

static inline NativeUnits package_link_units(const NativePaths *paths) {
    return paths->staged.count || paths->staged.dir_count || paths->staged.framework_count ? paths->staged : paths->units;
}

/* Keep declared dependency order, then first-use order for standard imports. */
static inline Package *package_native_dependency(Package *p, size_t index) {
    if (index < p->dep_count)
        return p->deps[index];
    index -= p->dep_count;
    return index < p->import_count ? p->imports[index] : NULL;
}

static inline int package_source_headers(const Package *p) {
    return p->manifest.native_sources.type != TOML_UNKNOWN &&
           p->manifest.native_headers.type == TOML_ARRAY && p->manifest.native_headers.u.arr.size &&
           p->manifest.native_linked_symbols.type == TOML_UNKNOWN &&
           (p->manifest.native_libraries.type != TOML_ARRAY || !p->manifest.native_libraries.u.arr.size);
}

static inline void package_select_native_paths(Graph *graph, MeoSourceBuild *build) {
    if (build->needs_native)
        for (Package *p = graph->packages; p; p = p->next) {
            p->uses_symbol = build->uses_symbol;
            p->omit_native = !build->needs_native(p);
            if (package_source_headers(p) && (build->needs_native(p) ||
                    (build->needs_units && build->needs_units(p)))) {
                p->omit_native = 0;
                build->source_headers = 1;
            }
            p->use_settings = build->needs_units && build->needs_units(p);
            p->use_units = p->manifest.native_units.type == TOML_ARRAY && p->use_settings;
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
int package_collect_native_paths(Graph *graph, Package *root, NativePaths *paths,
                                 const MeoNativeContract *contracts);
int package_free_native_paths(NativePaths *paths);
#endif
