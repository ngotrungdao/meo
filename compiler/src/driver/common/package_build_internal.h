#ifndef VO4_PACKAGE_BUILD_INTERNAL_H
#define VO4_PACKAGE_BUILD_INTERNAL_H

#include "compiler.h"
#include "package_build.h"
#include "package_manifest.h"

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
typedef struct {
    const wchar_t **headers, **libraries;
    size_t header_count, library_count;
} NativePaths;

typedef struct PackageBuild PackageBuild;
struct PackageBuild {
    Graph *graph;
    Package *package;
    NativePaths *paths;
    FILE *generated, *declarations, *symbols;
    Vo4ValidateNative validate_native;
    void *native_context;
    unsigned disabled_features;
    void *host;
    int (*prepare)(PackageBuild *);
    int (*finish)(PackageBuild *);
};

wchar_t *package_join(const wchar_t *a, const wchar_t *b);
wchar_t *package_wide(const char *s);
char *package_utf8(const wchar_t *s);
wchar_t *package_canonical(const wchar_t *path, int directory);
int package_inside(const wchar_t *root, const wchar_t *path);
char *package_read_file(const wchar_t *path, int *length);
int package_relative_path(const wchar_t *path);

int package_discover_modules(Package *package);
Package *package_load(Graph *graph, const wchar_t *path);
int package_check_collisions(Graph *graph);
Package *package_prepare_build(Graph *graph, const wchar_t *root, int update,
                               int targeted_update, int locked);
int package_generate_build(Graph *graph, Package *package, const Vo4Source *entry, size_t entry_count,
                           FILE **generated, FILE **declarations, FILE *symbols,
                           Vo4ValidateNative validate_native, void *native_context,
                           unsigned disabled_features);
int package_run_build(PackageBuild *build);
void package_free_graph(Graph *graph);
const void *package_resolve_module(void *context, const void *requester, const char *name);
int package_load_module(void *context, const void *owner, const char *name,
                        const Vo4Source **files, size_t *count);
int package_entry_sources(Graph *graph, Package *package,
                          const Vo4Source **files, size_t *count);
int package_write_local_lock(FILE *file, Graph *graph, Package *root);
int package_lock_equal(toml_datum_t a, toml_datum_t b);
int package_local_lock(Graph *graph, Package *root, int update, int locked);
int package_collect_native_paths(Graph *graph, Package *root, NativePaths *paths);
void package_free_native_paths(NativePaths *paths);
#ifndef _WIN32
const char **package_utf8_paths(const wchar_t **paths, size_t count);
void package_free_utf8_paths(const char **paths, size_t count);
#endif

#endif
