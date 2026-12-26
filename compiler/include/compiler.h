#ifndef MEO_COMPILER_H
#define MEO_COMPILER_H

#include <stddef.h>
#include <stdio.h>

typedef struct MeoSource {
    const char *path;
    const char *text;
} MeoSource;

typedef int (*MeoLoadModule)(void *context, const char *name, const MeoSource **sources, size_t *count);
/* Ordinary imports pass a bare module name. Standard imports pass "std.<name>"
   and require a distinct provider identity. The loader receives the bare name. */
typedef const void *(*MeoResolvePackage)(void *context, const void *requester, const char *module);
typedef int (*MeoLoadScopedModule)(void *context, const void *package, const char *module,
                                   const MeoSource **sources, size_t *count);
typedef int (*MeoValidateNative)(void *context, FILE *generated, FILE *declarations, FILE *symbols);
typedef int (*MeoUsesSymbol)(void *context, const char *name);
typedef void (*MeoMarkLinked)(void *module, const char *name);

enum {
    MEO_DISABLE_WEAK_SETS = 1u,
    MEO_DISABLE_WEAK_MAP_KEYS = 2u,
    MEO_DISABLE_FILESYSTEM = 4u,
    MEO_DISABLE_PROCESS = 8u,
    MEO_DISABLE_FILESYSTEM_CALLABLES = 16u,
    MEO_DISABLE_PROCESS_CHILDREN = 32u
};

/* Without a package resolver, std.* and builtin.* share the embedded
   provider snapshot. Compile generated C with the matching stdlib include
   directory for packages that supply a native header. */
int meo_generate(const char *path, const char *source, FILE *output, int require_main);
int meo_generate_sources(const MeoSource *sources, size_t count, FILE *output, int require_main);
int meo_generate_project(const MeoSource *sources, size_t count, FILE *output, int require_main,
                         MeoLoadModule load_module, void *context);
int meo_generate_native_project(const MeoSource *sources, size_t count, FILE *output, int require_main,
                                MeoLoadModule load_module, void *context,
                                FILE *declarations, FILE *symbols,
                                MeoValidateNative validate, void *validation_context);
int meo_generate_native_project_with_options(const MeoSource *sources, size_t count, FILE *output, int require_main,
                                             MeoLoadModule load_module, void *context,
                                             FILE *declarations, FILE *symbols,
                                             MeoValidateNative validate, void *validation_context,
                                             unsigned disabled_features);
int meo_generate_scoped_project(const MeoSource *sources, size_t count, FILE *output, int require_main,
                                const void *entry_package, MeoResolvePackage resolve_package,
                                MeoLoadScopedModule load_module, void *context);
int meo_generate_scoped_native_project(const MeoSource *sources, size_t count, FILE *output, int require_main,
                                       const void *entry_package, MeoResolvePackage resolve_package,
                                       MeoLoadScopedModule load_module, void *context,
                                       FILE *declarations, FILE *symbols,
                                       MeoValidateNative validate, void *validation_context);
int meo_generate_scoped_native_project_with_options(const MeoSource *sources, size_t count, FILE *output, int require_main,
                                                    const void *entry_package, MeoResolvePackage resolve_package,
                                                    MeoLoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols,
                                                    MeoValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int meo_generate_scoped_native_library_with_options(const MeoSource *sources, size_t count, FILE *output,
                                                    const void *entry_package, MeoResolvePackage resolve_package,
                                                    MeoLoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols, FILE *library_header,
                                                    MeoValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int meo_valid_module_name(const char *name);
/* Write the resolved source program as deterministic text without emitting C. */
int meo_dump_resolved_program(const MeoSource *sources, size_t count, FILE *output);

/*
 * Reusable check-only analysis. A context owns only in-memory source
 * overrides; each query creates and destroys its own compiler invocation.
 * Results own their copied strings until meo_analysis_result_destroy.
 */
typedef struct MeoAnalysisContext MeoAnalysisContext;
typedef struct {
    size_t source_id, begin, end;
    char *path;
} MeoAnalysisSpan;
typedef struct {
    unsigned id;
    int severity;
    int legacy_line;
    int truncated;
    MeoAnalysisSpan primary, declaration, origin;
    char message[512];
} MeoAnalysisDiagnostic;
typedef struct {
    char *kind;
    char *name;
    char *type;
    char *owner;
    char *path;
    size_t line, begin, end;
} MeoAnalysisSymbol;
typedef enum {
    MEO_ANALYSIS_OCCURRENCE_DECLARATION = 1,
    MEO_ANALYSIS_OCCURRENCE_REFERENCE = 2
} MeoAnalysisOccurrenceRole;
typedef struct {
    size_t source_id, begin, end;
    char *path;
    size_t symbol_index;
    int role;
    char *resolved_type;
} MeoAnalysisOccurrence;
typedef struct {
    int success;
    size_t diagnostic_count;
    int diagnostics_truncated;
    MeoAnalysisDiagnostic diagnostics[16];
    size_t symbol_count;
    MeoAnalysisSymbol *symbols;
    size_t occurrence_count;
    int occurrences_truncated;
    MeoAnalysisOccurrence *occurrences;
} MeoAnalysisResult;

/* Configured check-only query used by project/service clients. Raw source
   callers use meo_analysis_analyze instead. All callback pointers and
   package_context are borrowed for the synchronous query. */
typedef struct {
    const MeoSource *sources;
    size_t count;
    const void *entry_package;
    MeoResolvePackage resolve_package;
    MeoLoadScopedModule load_module;
    void *package_context;
    const char *(*readiness)(void *, const void *, const char *);
    const void *(*inline_provider)(const void *, const char *, const char **);
    int (*load_source)(void *, const void *, const char *, const char **,
                       MeoMarkLinked, void *, MeoUsesSymbol);
    int (*load_default_binding)(void *, const char *, const char *,
                                MeoSource *, const void **);
    unsigned disabled_features;
    int allow_non_entry_main;
} MeoAnalysisQuery;

MeoAnalysisContext *meo_analysis_create(void);
int meo_analysis_override_source(MeoAnalysisContext *context, const char *path,
                                 const char *text);
void meo_analysis_reset(MeoAnalysisContext *context);
void meo_analysis_destroy(MeoAnalysisContext *context);
/* The result must be zero-initialized. Returns 1 when a decision was
   produced; result->success reports whether the program was accepted. */
int meo_analysis_analyze(MeoAnalysisContext *context, const MeoSource *sources,
                         size_t count, MeoAnalysisResult *result);
int meo_analysis_analyze_query(MeoAnalysisContext *context,
                               const MeoAnalysisQuery *query,
                               MeoAnalysisResult *result);
/* Returns the active in-memory override for an exact path, or NULL. */
const char *meo_analysis_override_text(const MeoAnalysisContext *context,
                                       const char *path);
void meo_analysis_result_destroy(MeoAnalysisResult *result);

#endif
