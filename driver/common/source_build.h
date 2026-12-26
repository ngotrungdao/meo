#ifndef MEO_SOURCE_BUILD_H
#define MEO_SOURCE_BUILD_H

#include "compiler.h"

#ifdef _WIN32
typedef wchar_t PackagePath;
#else
typedef char PackagePath;
#endif

typedef struct {
    const PackagePath **files;
    size_t count;
} NativeUnits;

/* Borrowed only during synchronous backend invocation on this build thread. */
extern _Thread_local NativeUnits meo_link_units;
typedef struct MeoSourceBuild MeoSourceBuild;
struct MeoSourceBuild {
    const MeoSource *sources;
    size_t count;
    FILE *generated;
    FILE *declarations;
    FILE *symbols;
    int emit_only;
    unsigned disabled_features;
    MeoLoadModule load_module;
    void *module_context;
    MeoValidateNative validate_native;
    void *native_context;
    int (*save_generated)(void *, FILE *);
    int (*build_executable)(void *);
    void *output_context;
    const void *entry_package;
    int (*prepare)(MeoSourceBuild *, void *);
    void *prepare_context;
    MeoUsesSymbol uses_symbol;
    int (*needs_native)(const void *owner);
    int (*needs_units)(const void *owner);
    FILE *library_header;
    const PackagePath ***headers, ***libraries;
    size_t *header_count, *library_count;
    const char *target;
    MeoValidateNative adapter_validator;
    /* The package graph owns the source through code generation. */
    const char *(*readiness)(void *, const void *, const char *);
    /* Resolve a selected inline symbol in a provider or its direct dependencies. */
    const void *(*inline_provider)(const void *, const char *, const char **);
    int (*load_source)(void *, const void *, const char *, const char **, MeoMarkLinked, void *, MeoUsesSymbol);
    /* Optional default method declaration, borrowed from the build graph. */
    int (*load_default_binding)(void *, const char *, const char *, MeoSource *, const void **);
    /* Debug-profile outputs. The map stream is optional; when present the
       compiler writes the versioned sidecar and emits source-line directives. */
    FILE *debug_map;
    int source_debug_locals;
    int debug_tasks;
    const char *generated_source_path;
    int allow_non_entry_main;
};

/* Private synchronous editor query. All candidate pointers expire on return. */
enum { MEO_CURSOR_PARAMS = 48 };
typedef struct {
    const char *name, *type;
    int named;
} MeoCursorParameter;
typedef struct {
    const char *name, *kind, *type;
    unsigned count, generic_count;
    const char *type_names[MEO_CURSOR_PARAMS];
    MeoCursorParameter parameters[MEO_CURSOR_PARAMS];
} MeoCursorItem;
typedef struct MeoCursorQuery {
    const char *path;
    size_t offset;
    int reached, constructor;
    void *context;
    void (*emit)(void *, const MeoCursorItem *);
} MeoCursorQuery;
void compiler_cursor_query(MeoAnalysisContext *, MeoCursorQuery *);
void compiler_cursor_modules(MeoCursorQuery *);

/* Internal project mode keeps the public query ABI unchanged. */
int compiler_analyze_project_query(MeoAnalysisContext *context,
                               const MeoAnalysisQuery *query,
                               MeoAnalysisResult *result, int library);
int compiler_generate_source_build(const MeoSourceBuild *build, MeoResolvePackage resolve,
                                   MeoLoadScopedModule load, void *graph);
int driver_run_source_build(const MeoSourceBuild *build);

#endif
