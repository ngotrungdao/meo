#ifndef VO4_SOURCE_BUILD_H
#define VO4_SOURCE_BUILD_H

#include "compiler.h"

typedef struct {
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
} Vo4SourceBuild;

int driver_run_source_build(const Vo4SourceBuild *build);

#endif
