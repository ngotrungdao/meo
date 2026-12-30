#include "../../../driver/common/source_build.h"
#include "compiler_core_internal.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define FLOAT MeoWindowsFloat
#define _NO_BOOL_TYPEDEF
#include <windows.h>
#undef _NO_BOOL_TYPEDEF
#undef FLOAT
#undef BOOL
#undef VOID
#endif

/* Every compiler object lives until the end of its build, including on
   longjmp. Round each slot to the alignment of the arena's widest types. */
typedef union Allocation Allocation;
union Allocation {
    struct {
        Allocation *next;
        size_t remaining;
    } chunk;
    long double number;
    uint64_t integer;
    void (*function)(void);
};

typedef struct CompilerResources {
    jmp_buf recovery;
    jmp_buf *statement;
    Allocation *allocations;
    FILE *function_output;
#ifdef _WIN32
    wchar_t function_output_path[MAX_PATH];
#endif
} CompilerResources;

_Thread_local CompilerContext *meo_context;

FILE *open_function_output(void) {
    CompilerResources *resources = meo_context->resources;
#ifdef _WIN32
    wchar_t directory[MAX_PATH];
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (length && length < MAX_PATH &&
        GetTempFileNameW(directory, L"vof", 0, resources->function_output_path))
        resources->function_output = _wfopen(resources->function_output_path, L"w+b");
    else
        *resources->function_output_path = 0;
#else
    resources->function_output = tmpfile();
#endif
    if (!resources->function_output)
        fail("could not open temporary C output");
    return resources->function_output;
}

void locate(Token token) {
    meo_context->location = token.range;
    meo_context->line = token.line;
    if (token.path)
        meo_context->source_path = token.path;
}

/* IDs identify format templates, independently of user-supplied arguments. */
static uint32_t diagnostic_id(const char *format) {
    uint32_t id = 2166136261u;
    for (; *format; ++format)
        id = (id ^ (unsigned char)*format) * 16777619u;
    return id;
}

static void snapshot(Diagnostic *d, DiagnosticSpan *span, SourceRange range, const char *fallback) {
    const char *path = range.file ? range.file->path : fallback;
    if (path) {
        int n = snprintf(span->path, sizeof span->path, "%s", path);
        if (n < 0 || (size_t)n >= sizeof span->path) d->truncated = 1;
    }
    /* Count from the oldest registration so IDs survive later insertions. */
    for (SourceFile *file = range.file; file; file = file->next)
        ++span->source_id;
    span->begin = range.begin;
    span->end = range.end;
}

static void render_first(const Diagnostic *d, const char *path, const char *format, va_list args) {
    fprintf(stderr, "%s:%d: ", path, d->legacy_line);
    /* A bounded editor snapshot must never truncate V1 terminal output. */
    if (d->truncated) vfprintf(stderr, format, args);
    else fputs(d->message, stderr);
    fputc('\n', stderr);
}

void compiler_stop(void) {
    longjmp(meo_context->resources->recovery, 1);
}

static void collect_error(DiagnosticSeverity severity, SourceRange primary, SourceRange previous, const char *format, va_list args) {
    CompilerContext *ctx = meo_context;
    DiagnosticReport *report = ctx->report;
    if (report && report->count >= DIAGNOSTIC_LIMIT) compiler_stop();
    Diagnostic local = {0};
    Diagnostic *d = report ? &report->entries[report->count++] : &local;
    d->id = diagnostic_id(format);
    d->severity = severity;
    d->legacy_line = ctx->line;
    snapshot(d, &d->primary, primary, ctx->source_path);
    snapshot(d, &d->declaration, previous, NULL);
    if (ctx->active) {
        snapshot(d, &d->origin, ctx->active->first_use, NULL);
        if (!previous.file) snapshot(d, &d->declaration, ctx->active->name.range, NULL);
    }
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(d->message, sizeof d->message, format, copy);
    va_end(copy);
    if (n < 0 || (size_t)n >= sizeof d->message) d->truncated = 1;
    if (!report) render_first(d, ctx->source_path, format, args);
    else if (report->count == DIAGNOSTIC_LIMIT) report->limit_reached = 1;
}

void fatal_error(const char *format, ...) {
    va_list args;
    va_start(args, format);
    collect_error(DIAG_FATAL, meo_context->location, (SourceRange){0}, format, args);
    va_end(args);
    compiler_stop();
}

void fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    collect_error(DIAG_ERROR, meo_context->location, (SourceRange){0}, format, args);
    va_end(args);
    compiler_stop();
}

void declaration_error(Token token, Token previous, const char *format, ...) {
    va_list args;
    va_start(args, format);
    collect_error(DIAG_ERROR, token.range, previous.range, format, args);
    va_end(args);
    compiler_stop();
}

/* Only explicit grammar mismatches can unwind to a statement boundary.
   All other failures bypass this checkpoint, including allocator failures. */
void syntax_error(Token token, const char *format, ...) {
    va_list args;
    va_start(args, format);
    collect_error(DIAG_ERROR, token.range, (SourceRange){0}, format, args);
    va_end(args);
    CompilerResources *resources = meo_context->resources;
    DiagnosticReport *report = meo_context->report;
    if (report && !report->limit_reached && resources->statement)
        longjmp(*resources->statement, 1);
    compiler_stop();
}

Statement *try_statement(Parser *p, int depth, Statement *(*parse)(Parser *, int)) {
    CompilerResources *resources = meo_context->resources;
    jmp_buf boundary;
    jmp_buf *outer = resources->statement;
    resources->statement = &boundary;
    if (setjmp(boundary)) {
        resources->statement = outer;
        return NULL;
    }
    Statement *result = parse(p, depth);
    resources->statement = outer;
    return result;
}

void *allocate(size_t bytes) {
    CompilerResources *resources = meo_context->resources;
    const size_t unit = sizeof(Allocation);
    const size_t capacity = 16384 / unit - 1;
    size_t slots = bytes ? 1 + (bytes - 1) / unit : 1;
    if (!resources->allocations || slots > resources->allocations->chunk.remaining) {
        if (slots >= SIZE_MAX / unit) fatal_error("out of memory");
        size_t count = slots > capacity ? slots : capacity;
        Allocation *block = calloc(count + 1, unit);
        if (!block) fatal_error("out of memory");
        if (slots > capacity && resources->allocations) {
            /* Keep the current chunk available after a large request. */
            block->chunk.next = resources->allocations->chunk.next;
            resources->allocations->chunk.next = block;
            return block + 1;
        }
        block->chunk.next = resources->allocations;
        block->chunk.remaining = count;
        resources->allocations = block;
    }
    resources->allocations->chunk.remaining -= slots;
    return resources->allocations + 1 + resources->allocations->chunk.remaining;
}

int equal(const char *a, const char *b) { return strcmp(a, b) == 0; }

/* Keep every mutable object outside the frame containing setjmp. The C
   standard leaves changed nonvolatile locals in that frame indeterminate. */
static int run_protected(CompilerResources *resources, int (*action)(void *), void *input) {
    if (setjmp(resources->recovery) != 0)
        return 0;
    return action(input);
}

int compiler_with_context(int (*action)(void *), void *input) {
    CompilerResources resources = {0};
    CompilerContext context = {.resources = &resources, .source_path = "<input>", .line = 1};
    context.unindexed = &context.functions;
    context.next_type_use = context.type_use_tail = &context.type_uses;
    context.next_generic_call = context.generic_call_tail = &context.generic_calls;

    CompilerContext *previous = meo_context;
    meo_context = &context;
    int ok = run_protected(&resources, action, input);
    /* Unpublish all borrowed graph pointers and callbacks before freeing
       anything. Nested embedding calls resume the surrounding build. */
    if (context.debug_cleanup)
        context.debug_cleanup(context.debug_cleanup_data);
    meo_context = previous;
    if (resources.function_output && fclose(resources.function_output))
        ok = 0;
#ifdef _WIN32
    if (*resources.function_output_path && !DeleteFileW(resources.function_output_path))
        ok = 0;
#endif
    while (resources.allocations) {
        Allocation *block = resources.allocations;
        resources.allocations = block->chunk.next;
        free(block);
    }
    return ok;
}

/* Resolve manifest names in the declaring module only. No borrowed
   manifest pointers survive this call. */
static void mark_linked_external(void *binding, const char *name) {
    Module *module = binding;
    for (Function *fn = meo_context->functions; fn; fn = fn->next) {
        if (!fn->external || token_module(fn->name) != module || !equal(native_symbol(fn), name))
            continue;
        if (fn->linked_external) {
            locate(fn->name);
            fail("duplicate native.linked_symbols entry '%s'", name);
        }
        fn->linked_external = 1;
        return;
    }
    locate(module->first_use);
    fail("native.linked_symbols entry '%s' is not an external function in module '%s'", name, module->name);
}

typedef struct {
    const MeoSourceBuild *input;
    MeoResolvePackage resolve;
    MeoLoadScopedModule load;
    void *graph;
    DiagnosticReport *report;
    FILE *program_dump;
    int (*capture)(void *);
    void *capture_context;
    SemanticObserver *semantic_observer;
} Generation;

static int generate_source(void *data) {
    Generation *request = data;
    MeoSourceBuild build = *request->input;
    void *graph = request->graph;
    CompilerContext *context = meo_context;
    context->report = request->report;
    context->semantic_observer = request->semantic_observer;
    if (!build.count || !build.sources)
        fail("no input files");
    context->source_path = build.sources[0].path;
    context->disabled_features = build.disabled_features;
    context->allow_non_entry_main = build.allow_non_entry_main;
    context->package_resolver = request->resolve;
    context->package_context = graph;
    context->use_installed_providers = build.load_source != NULL;
    context->default_binding_loader = build.load_default_binding;
    context->readiness = build.readiness;
    SourceUnit *units = compiler_load_modules(build.sources, build.count, build.load_module, request->load,
                                             build.entry_package, build.module_context);
    if (build.load_source)
        for (Module *m = first_module(); m; m = m->next) {
            m->native_source = NULL;
            if (!build.load_source(graph, m->standard_source ? m->standard_source : m->package,
                                   m->name, &m->native_source, mark_linked_external, m, NULL)) {
                locate(m->first_use);
                fail("cannot read native.source for module '%s'", m->name);
            }
        }
    validate_generic_alias_names();
    validate_selective_imports(units);
    validate_deferred_class_fields();
    validate_module_finals();
    specialize_functions();
    validate_functions(!build.emit_only);
    /* A diagnostic request ends after semantic analysis. Only an emitting
       package host needs a way to validate external definitions. */
    if (!request->report && request->resolve && !build.prepare && !build.validate_native)
        for (Function *function = meo_context->functions; function; function = function->next)
            if (function->external && !source_external(function)) {
                locate(function->name);
                fail("external functions are not supported in package builds");
            }
    sema_effects_reset();
    context->effect_discovery = 1;
    discover_specializations();
    context->effect_discovery = 0;
    seal_specializations();
    sema_effects_check();
    if (context->report) {
        if (context->report->count) return 0;
        sema_check_resource_flows();
        return request->capture ? request->capture(request->capture_context) : 1;
    }
    if (request->program_dump) return sema_program_dump(request->program_dump, build.sources[0].path);
    emit_program(&build);
    return !build.validate_native ||
           build.validate_native(build.native_context, build.generated, build.declarations, build.symbols);
}

/* Internal front end entry. Never open an emission stream in this mode. */
int compiler_check_sources(const MeoSource *sources, size_t count, DiagnosticReport *report) {
    if (!report) return 0;
    memset(report, 0, sizeof *report);
    MeoSourceBuild build = {.sources = sources, .count = count};
    return compiler_check_source_build(&build, report, NULL, NULL);
}

int compiler_check_source_build(const MeoSourceBuild *build, DiagnosticReport *report,
                                int (*capture)(void *), void *capture_context) {
    return compiler_check_source_build_with_package(
        build, report, capture, capture_context, NULL, NULL, NULL, NULL);
}

int compiler_check_source_build_with_observer(
    const MeoSourceBuild *build, DiagnosticReport *report,
    int (*capture)(void *), void *capture_context, SemanticObserver *observer) {
    return compiler_check_source_build_with_package(
        build, report, capture, capture_context, observer, NULL, NULL, NULL);
}

int compiler_check_source_build_with_package(
    const MeoSourceBuild *build, DiagnosticReport *report,
    int (*capture)(void *), void *capture_context, SemanticObserver *observer,
    MeoResolvePackage resolve, MeoLoadScopedModule load_module, void *graph) {
    if (!build || !report) return 0;
    memset(report, 0, sizeof *report);
    Generation request = {.input = build, .report = report, .capture = capture,
                          .capture_context = capture_context,
                          .semantic_observer = observer, .resolve = resolve,
                          .load = load_module, .graph = graph};
    return compiler_with_context(generate_source, &request);
}

int meo_dump_resolved_program(const MeoSource *sources, size_t count, FILE *output) {
    if (!sources || !count || !output) return 0;
    MeoSourceBuild build = {.sources = sources, .count = count};
    Generation request = {.input = &build, .program_dump = output};
    return compiler_with_context(generate_source, &request);
}

int compiler_generate_source_build(const MeoSourceBuild *input, MeoResolvePackage resolve,
                                   MeoLoadScopedModule load, void *graph) {
    Generation request = {input, resolve, load, graph};
    return compiler_with_context(generate_source, &request);
}

int meo_generate_project(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                         MeoLoadModule load_module, void *context) {
    const MeoSourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .load_module = load_module, .module_context = context,
    };
    return compiler_generate_source_build(&build, NULL, NULL, NULL);
}

int meo_generate_native_project(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                                MeoLoadModule load_module, void *context,
                                FILE *declarations, FILE *symbols,
                                MeoValidateNative validate, void *validation_context) {
    return meo_generate_native_project_with_options(sources, count, destination, require_main, load_module,
                                                    context, declarations, symbols, validate, validation_context, 0);
}

int meo_generate_native_project_with_options(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                                             MeoLoadModule load_module, void *context,
                                             FILE *declarations, FILE *symbols,
                                             MeoValidateNative validate, void *validation_context,
                                             unsigned disabled_features) {
    if (!declarations || !symbols || !validate) {
        fputs("invalid external declaration output\n", stderr);
        return 0;
    }
    const MeoSourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .load_module = load_module, .module_context = context,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
    };
    return compiler_generate_source_build(&build, NULL, NULL, NULL);
}

int meo_generate_scoped_project(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                                const void *entry_package, MeoResolvePackage resolve_package,
                                MeoLoadScopedModule load_module, void *context) {
    if (!entry_package || !resolve_package || !load_module) {
        fputs("invalid package-scoped compiler input\n", stderr);
        return 0;
    }
    const MeoSourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .entry_package = entry_package,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int meo_generate_scoped_native_project(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                                       const void *entry_package, MeoResolvePackage resolve_package,
                                       MeoLoadScopedModule load_module, void *context,
                                       FILE *declarations, FILE *symbols,
                                       MeoValidateNative validate, void *validation_context) {
    return meo_generate_scoped_native_project_with_options(sources, count, destination, require_main,
                                                           entry_package, resolve_package, load_module, context,
                                                           declarations, symbols, validate, validation_context, 0);
}

int meo_generate_scoped_native_project_with_options(const MeoSource *sources, size_t count, FILE *destination, int require_main,
                                                    const void *entry_package, MeoResolvePackage resolve_package,
                                                    MeoLoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols,
                                                    MeoValidateNative validate, void *validation_context,
                                                    unsigned disabled_features) {
    if (!entry_package || !resolve_package || !load_module || !declarations || !symbols || !validate) {
        fputs("invalid package-scoped native compiler input\n", stderr);
        return 0;
    }
    const MeoSourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .entry_package = entry_package,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int meo_generate_scoped_native_library_with_options(const MeoSource *sources, size_t count, FILE *destination,
                                                    const void *entry_package, MeoResolvePackage resolve_package,
                                                    MeoLoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols, FILE *library_header,
                                                    MeoValidateNative validate, void *validation_context,
                                                    unsigned disabled_features) {
    if (!entry_package || !resolve_package || !load_module || !declarations || !symbols ||
        !library_header || !validate) {
        fputs("invalid package-scoped library compiler input\n", stderr);
        return 0;
    }
    const MeoSourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = 1,
        .entry_package = entry_package,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
        .library_header = library_header,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int meo_generate_sources(const MeoSource *sources, size_t count, FILE *output, int require_main) {
    return meo_generate_project(sources, count, output, require_main, NULL, NULL);
}

int meo_generate(const char *path, const char *source, FILE *destination, int require_main) {
    MeoSource input = {path, source};
    return meo_generate_sources(&input, 1, destination, require_main);
}
