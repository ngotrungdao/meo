#include "driver/common/source_build.h"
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
#define FLOAT VoWindowsFloat
#define _NO_BOOL_TYPEDEF
#include <windows.h>
#undef _NO_BOOL_TYPEDEF
#undef FLOAT
#undef BOOL
#undef VOID
#endif

/* Every compiler object lives until release_allocations, including on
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

static Allocation *allocations;
static FILE *function_output;
#ifdef _WIN32
static wchar_t function_output_path[MAX_PATH];
#endif

FILE *open_function_output(void) {
#ifdef _WIN32
    wchar_t directory[MAX_PATH];
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (length && length < MAX_PATH &&
        GetTempFileNameW(directory, L"vof", 0, function_output_path))
        function_output = _wfopen(function_output_path, L"w+b");
    else
        *function_output_path = 0;
#else
    function_output = tmpfile();
#endif
    if (!function_output)
        fail("could not open temporary C output");
    return function_output;
}
static jmp_buf recovery;
static const char *source_path;
int line;
Function *functions;
Class *classes;
StructType *structs;
Module *entry_module;
unsigned vo4_disabled_features;

void locate(Token token) {
    line = token.line;
    if (token.path)
        source_path = token.path;
}

void fail(const char *format, ...) {
    va_list arguments;
    fprintf(stderr, "%s:%d: ", source_path, line);
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    longjmp(recovery, 1);
}

void *allocate(size_t bytes) {
    const size_t unit = sizeof(Allocation);
    const size_t capacity = 16384 / unit - 1;
    size_t slots = bytes ? 1 + (bytes - 1) / unit : 1;
    if (!allocations || slots > allocations->chunk.remaining) {
        if (slots >= SIZE_MAX / unit) fail("out of memory");
        size_t count = slots > capacity ? slots : capacity;
        Allocation *block = calloc(count + 1, unit);
        if (!block) fail("out of memory");
        if (slots > capacity && allocations) {
            /* Keep the current chunk available after a large request. */
            block->chunk.next = allocations->chunk.next;
            allocations->chunk.next = block;
            return block + 1;
        }
        block->chunk.next = allocations;
        block->chunk.remaining = count;
        allocations = block;
    }
    allocations->chunk.remaining -= slots;
    return allocations + 1 + allocations->chunk.remaining;
}

int equal(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void reset_project(void) {
    entry_module = NULL;
    functions = NULL;
    reset_function_index();
    reset_generics();
    classes = NULL;
    structs = NULL;
    struct_layouts = NULL;
    map_types = NULL;
    reset_nested_lists();
}

static void release_allocations(void) {
    /* Detach borrowed driver data before releasing the compiler arena. */
    compiler_reset_modules(NULL, NULL, 0);
    source_path = "<input>";
    vo4_disabled_features = 0;
    reset_bindings();
    reset_project();
    if (function_output) {
        fclose(function_output);
        function_output = NULL;
    }
#ifdef _WIN32
    if (*function_output_path) {
        DeleteFileW(function_output_path);
        *function_output_path = 0;
    }
#endif
    while (allocations) {
        Allocation *block = allocations;
        allocations = block->chunk.next;
        free(block);
    }
}

/* Resolve manifest names in the declaring module only. No borrowed
   manifest pointers survive this call. */
static void mark_linked_external(void *binding, const char *name) {
    Module *module = binding;
    for (Function *fn = functions; fn; fn = fn->next) {
        if (!fn->external || token_module(fn->name) != module || !equal(fn->name.text, name))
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

int compiler_generate_source_build(const Vo4SourceBuild *input, Vo4ResolvePackage resolve,
                                   Vo4LoadScopedModule load, void *graph) {
    Vo4SourceBuild build = *input;
    reset_project();
    source_path = build.count ? build.sources[0].path : "<input>";
    vo4_disabled_features = build.disabled_features;
    compiler_reset_modules(resolve, graph, build.load_source != NULL);
    compiler_set_default_binding_loader(build.load_default_binding);
    compiler_readiness = build.readiness;
    line = 1;
    if (setjmp(recovery) != 0) {
        release_allocations();
        return 0;
    }
    if (!build.count)
        fail("no input files");
    SourceUnit *units = compiler_load_modules(build.sources, build.count, build.load_module, load,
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
    validate_generic_struct_names();
    validate_selective_imports(units);
    specialize_functions();
    validate_functions(!build.emit_only);
    if (resolve && !build.prepare && !build.validate_native)
        for (Function *function = functions; function; function = function->next)
            if (function->external && !source_external(function)) {
                locate(function->name);
                fail("external functions are not supported in package builds");
            }
    discover_specializations();
    seal_specializations();
    emit_program(&build);
    int ok = !build.validate_native ||
             build.validate_native(build.native_context, build.generated, build.declarations, build.symbols);
    release_allocations();
    return ok;
}

int vo4_generate_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                         Vo4LoadModule load_module, void *context) {
    const Vo4SourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .load_module = load_module, .module_context = context,
    };
    return compiler_generate_source_build(&build, NULL, NULL, NULL);
}

int vo4_generate_native_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                Vo4LoadModule load_module, void *context,
                                FILE *declarations, FILE *symbols,
                                Vo4ValidateNative validate, void *validation_context) {
    return vo4_generate_native_project_with_options(sources, count, destination, require_main, load_module,
                                                    context, declarations, symbols, validate, validation_context, 0);
}

int vo4_generate_native_project_with_options(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                             Vo4LoadModule load_module, void *context,
                                             FILE *declarations, FILE *symbols,
                                             Vo4ValidateNative validate, void *validation_context,
                                             unsigned disabled_features) {
    if (!declarations || !symbols || !validate) {
        fputs("invalid external declaration output\n", stderr);
        return 0;
    }
    const Vo4SourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .load_module = load_module, .module_context = context,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
    };
    return compiler_generate_source_build(&build, NULL, NULL, NULL);
}

int vo4_generate_scoped_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                const void *entry_package, Vo4ResolvePackage resolve_package,
                                Vo4LoadScopedModule load_module, void *context) {
    if (!entry_package || !resolve_package || !load_module) {
        fputs("invalid package-scoped compiler input\n", stderr);
        return 0;
    }
    const Vo4SourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .entry_package = entry_package,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int vo4_generate_scoped_native_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                       const void *entry_package, Vo4ResolvePackage resolve_package,
                                       Vo4LoadScopedModule load_module, void *context,
                                       FILE *declarations, FILE *symbols,
                                       Vo4ValidateNative validate, void *validation_context) {
    return vo4_generate_scoped_native_project_with_options(sources, count, destination, require_main,
                                                           entry_package, resolve_package, load_module, context,
                                                           declarations, symbols, validate, validation_context, 0);
}

int vo4_generate_scoped_native_project_with_options(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features) {
    if (!entry_package || !resolve_package || !load_module || !declarations || !symbols || !validate) {
        fputs("invalid package-scoped native compiler input\n", stderr);
        return 0;
    }
    const Vo4SourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = !require_main,
        .entry_package = entry_package,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int vo4_generate_scoped_native_library_with_options(const Vo4Source *sources, size_t count, FILE *destination,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols, FILE *library_header,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features) {
    if (!entry_package || !resolve_package || !load_module || !declarations || !symbols ||
        !library_header || !validate) {
        fputs("invalid package-scoped library compiler input\n", stderr);
        return 0;
    }
    const Vo4SourceBuild build = {
        .sources = sources, .count = count, .generated = destination,
        .emit_only = 1,
        .entry_package = entry_package,
        .declarations = declarations, .symbols = symbols, .disabled_features = disabled_features,
        .validate_native = validate, .native_context = validation_context,
        .library_header = library_header,
    };
    return compiler_generate_source_build(&build, resolve_package, load_module, context);
}

int vo4_generate_sources(const Vo4Source *sources, size_t count, FILE *output, int require_main) {
    return vo4_generate_project(sources, count, output, require_main, NULL, NULL);
}

int vo4_generate(const char *path, const char *source, FILE *destination, int require_main) {
    Vo4Source input = {path, source};
    return vo4_generate_sources(&input, 1, destination, require_main);
}
