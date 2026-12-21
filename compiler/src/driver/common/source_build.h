#ifndef VO4_SOURCE_BUILD_H
#define VO4_SOURCE_BUILD_H

#include "compiler.h"

#ifdef _WIN32
typedef wchar_t PackagePath;
#else
typedef char PackagePath;
#endif

typedef struct Vo4SourceBuild Vo4SourceBuild;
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
    FILE *library_header;
    const PackagePath ***headers, ***libraries;
    size_t *header_count, *library_count;
    const char *target;
    Vo4ValidateNative adapter_validator;
    int installed_providers;
};

int compiler_generate_source_build(const Vo4SourceBuild *build, Vo4ResolvePackage resolve,
                                   Vo4LoadScopedModule load, void *graph);
int driver_run_source_build(const Vo4SourceBuild *build);

#endif
