#ifndef VO4_COMPILER_H
#define VO4_COMPILER_H

#include <stddef.h>
#include <stdio.h>

typedef struct Vo4Source {
    const char *path;
    const char *text;
} Vo4Source;

typedef int (*Vo4LoadModule)(void *context, const char *name, const Vo4Source **sources, size_t *count);
/* Ordinary imports pass a bare module name. Standard imports pass "std.<name>"
   and require a distinct provider identity. The loader receives the bare name. */
typedef const void *(*Vo4ResolvePackage)(void *context, const void *requester, const char *module);
typedef int (*Vo4LoadScopedModule)(void *context, const void *package, const char *module,
                                   const Vo4Source **sources, size_t *count);
typedef int (*Vo4ValidateNative)(void *context, FILE *generated, FILE *declarations, FILE *symbols);

enum {
    VO4_DISABLE_WEAK_SETS = 1u,
    VO4_DISABLE_WEAK_MAP_KEYS = 2u,
    VO4_DISABLE_FILESYSTEM = 4u,
    VO4_DISABLE_PROCESS = 8u,
    VO4_DISABLE_FILESYSTEM_CALLABLES = 16u,
    VO4_DISABLE_PROCESS_CHILDREN = 32u
};

/* Without a package resolver, std.* and builtin.* share the embedded
   provider snapshot. Compile generated C with the matching stdlib include
   directory for packages that supply a native header. */
int vo4_generate(const char *path, const char *source, FILE *output, int require_main);
int vo4_generate_sources(const Vo4Source *sources, size_t count, FILE *output, int require_main);
int vo4_generate_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                         Vo4LoadModule load_module, void *context);
int vo4_generate_native_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                Vo4LoadModule load_module, void *context,
                                FILE *declarations, FILE *symbols,
                                Vo4ValidateNative validate, void *validation_context);
int vo4_generate_native_project_with_options(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                             Vo4LoadModule load_module, void *context,
                                             FILE *declarations, FILE *symbols,
                                             Vo4ValidateNative validate, void *validation_context,
                                             unsigned disabled_features);
int vo4_generate_scoped_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                const void *entry_package, Vo4ResolvePackage resolve_package,
                                Vo4LoadScopedModule load_module, void *context);
int vo4_generate_scoped_native_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                       const void *entry_package, Vo4ResolvePackage resolve_package,
                                       Vo4LoadScopedModule load_module, void *context,
                                       FILE *declarations, FILE *symbols,
                                       Vo4ValidateNative validate, void *validation_context);
int vo4_generate_scoped_native_project_with_options(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int vo4_generate_scoped_native_library_with_options(const Vo4Source *sources, size_t count, FILE *output,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols, FILE *library_header,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int vo4_valid_module_name(const char *name);
/* Write the resolved source program as deterministic text without emitting C. */
int vo4_dump_resolved_program(const Vo4Source *sources, size_t count, FILE *output);

/*
 * Reusable check-only analysis. A context owns only in-memory source
 * overrides; each query creates and destroys its own compiler invocation.
 * Results own their copied strings until vo4_analysis_result_destroy.
 */
typedef struct Vo4AnalysisContext Vo4AnalysisContext;
typedef struct {
    size_t source_id, begin, end;
    char path[256];
} Vo4AnalysisSpan;
typedef struct {
    unsigned id;
    int severity;
    int legacy_line;
    int truncated;
    Vo4AnalysisSpan primary, declaration, origin;
    char message[512];
} Vo4AnalysisDiagnostic;
typedef struct {
    char *kind;
    char *name;
    char *type;
    char *owner;
    char *path;
    size_t line, begin, end;
} Vo4AnalysisSymbol;
typedef struct {
    int success;
    size_t diagnostic_count;
    int diagnostics_truncated;
    Vo4AnalysisDiagnostic diagnostics[16];
    size_t symbol_count;
    Vo4AnalysisSymbol *symbols;
} Vo4AnalysisResult;

Vo4AnalysisContext *vo4_analysis_create(void);
int vo4_analysis_override_source(Vo4AnalysisContext *context, const char *path,
                                 const char *text);
void vo4_analysis_reset(Vo4AnalysisContext *context);
void vo4_analysis_destroy(Vo4AnalysisContext *context);
/* The result must be zero-initialized. Returns 1 when a decision was
   produced; result->success reports whether the program was accepted. */
int vo4_analysis_analyze(Vo4AnalysisContext *context, const Vo4Source *sources,
                         size_t count, Vo4AnalysisResult *result);
void vo4_analysis_result_destroy(Vo4AnalysisResult *result);

#endif
