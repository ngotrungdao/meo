#ifndef VO4_SOURCE_BUILD_H
#define VO4_SOURCE_BUILD_H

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
extern _Thread_local NativeUnits vo4_link_units;
typedef struct Vo4SourceBuild Vo4SourceBuild;
/* Positive for live, zero for inactive, negative for unknown declarations.
   Providers without a declaration catalog may conservatively return zero. */
typedef int (*Vo4UsesSymbol)(void *context, const char *name);
typedef void (*Vo4MarkLinked)(void *module, const char *name);
struct Vo4SourceBuild {
    const Vo4Source *sources;
    size_t count;
    FILE *generated;
    FILE *declarations;
    FILE *symbols;
    int emit_only;
    unsigned disabled_features;
    Vo4LoadModule load_module;
    void *module_context;
    Vo4ValidateNative validate_native;
    void *native_context;
    int (*save_generated)(void *, FILE *);
    int (*build_executable)(void *);
    void *output_context;
    const void *entry_package;
    int (*prepare)(Vo4SourceBuild *, void *);
    void *prepare_context;
    Vo4UsesSymbol uses_symbol;
    int (*needs_native)(const void *owner);
    int (*needs_units)(const void *owner);
    FILE *library_header;
    const PackagePath ***headers, ***libraries;
    size_t *header_count, *library_count;
    const char *target;
    Vo4ValidateNative adapter_validator;
    /* The package graph owns the source through code generation. */
    const char *(*readiness)(void *, const void *, const char *);
    /* Resolve a selected inline symbol in a provider or its direct dependencies. */
    const void *(*inline_provider)(const void *, const char *, const char **);
    int (*load_source)(void *, const void *, const char *, const char **, Vo4MarkLinked, void *, Vo4UsesSymbol);
    /* Optional default method declaration, borrowed from the build graph. */
    int (*load_default_binding)(void *, const char *, const char *, Vo4Source *, const void **);
    /* Debug-profile outputs. The map stream is optional; when present the
       compiler writes the versioned sidecar and emits source-line directives. */
    FILE *debug_map;
    const char *generated_source_path;
};

int compiler_generate_source_build(const Vo4SourceBuild *build, Vo4ResolvePackage resolve,
                                   Vo4LoadScopedModule load, void *graph);
int driver_run_source_build(const Vo4SourceBuild *build);

#endif
