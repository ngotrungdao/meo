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

typedef struct Allocation {
    struct Allocation *next;
} Allocation;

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
    Allocation *block;
    if (bytes > SIZE_MAX - sizeof(*block))
        fail("out of memory");
    block = calloc(1, sizeof(*block) + bytes);
    if (!block)
        fail("out of memory");
    block->next = allocations;
    allocations = block;
    return block + 1;
}

int equal(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void release_allocations(void) {
    reset_bindings();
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
        allocations = block->next;
        free(block);
    }
}

static int generate_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                            Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                            Vo4ResolvePackage resolve, const void *entry_package, void *context,
                            FILE *declarations, FILE *symbols,
                            Vo4ValidateNative validate, void *validation_context, unsigned disabled_features,
                            FILE *library_header) {
    source_path = count ? sources[0].path : "<input>";
    functions = NULL;
    reset_generics();
    classes = NULL;
    structs = NULL;
    struct_layouts = NULL;
    map_types = NULL;
    reset_nested_lists();
    vo4_disabled_features = disabled_features;
    entry_module = NULL;
    compiler_reset_modules(resolve, context);
    line = 1;
    if (setjmp(recovery) != 0) {
        release_allocations();
        return 0;
    }
    if (!count)
        fail("no input files");
    SourceUnit *units = compiler_load_modules(sources, count, load_module, load_scoped,
                                             entry_package, context);
    validate_generic_struct_names();
    validate_selective_imports(units);
    specialize_functions();
    validate_functions(require_main);
    if (resolve && !validate)
        for (Function *function = functions; function; function = function->next)
            if (function->external) {
                locate(function->name);
                fail("external functions are not supported in package builds");
            }
    discover_specializations();
    seal_specializations();
    emit_program(destination, declarations, symbols, library_header);
    if (validate && !validate(validation_context, destination, declarations, symbols)) {
        release_allocations();
        return 0;
    }
    release_allocations();
    return 1;
}

int vo4_generate_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                         Vo4LoadModule load_module, void *context) {
    return generate_project(sources, count, destination, require_main, load_module, NULL, NULL, NULL, context,
                            NULL, NULL, NULL, NULL, 0, NULL);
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
    return generate_project(sources, count, destination, require_main, load_module, NULL, NULL, NULL, context,
                            declarations, symbols, validate, validation_context, disabled_features, NULL);
}

int vo4_generate_scoped_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                const void *entry_package, Vo4ResolvePackage resolve_package,
                                Vo4LoadScopedModule load_module, void *context) {
    if (!entry_package || !resolve_package || !load_module) {
        fputs("invalid package-scoped compiler input\n", stderr);
        return 0;
    }
    return generate_project(sources, count, destination, require_main, NULL, load_module,
                            resolve_package, entry_package, context, NULL, NULL, NULL, NULL, 0, NULL);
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
    return generate_project(sources, count, destination, require_main, NULL, load_module,
                            resolve_package, entry_package, context, declarations, symbols,
                            validate, validation_context, disabled_features, NULL);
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
    return generate_project(sources, count, destination, 0, NULL, load_module,
                            resolve_package, entry_package, context, declarations, symbols,
                            validate, validation_context, disabled_features, library_header);
}

int vo4_generate_sources(const Vo4Source *sources, size_t count, FILE *output, int require_main) {
    return vo4_generate_project(sources, count, output, require_main, NULL, NULL);
}

int vo4_generate(const char *path, const char *source, FILE *destination, int require_main) {
    Vo4Source input = {path, source};
    return vo4_generate_sources(&input, 1, destination, require_main);
}
