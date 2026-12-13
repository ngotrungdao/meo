#include "compiler.h"
#include "compiler_internal.h"
#include <setjmp.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define FLOAT VoWindowsFloat
#include <windows.h>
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
static Module *modules;
static SourceUnit *units;
static Vo4ResolvePackage package_resolver;
static void *package_context;
static unsigned module_scope_count;
static char filesystem_package, native_package, console_package, process_package;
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

static Module *module_in_package(Token name, const void *package) {
    for (Module *module = modules; module; module = module->next)
        if (module->package == package && equal(module->name, name.text))
            return module;
    Module *module = allocate(sizeof(*module));
    module->name = name.text;
    module->first_use = name;
    module->package = package;
    if (package_resolver) {
        if (module_scope_count == UINT_MAX)
            fail("too many package-scoped modules");
        module->scope_id = ++module_scope_count;
    }
    module->next = modules;
    modules = module;
    return module;
}

Module *module_named(Token name) {
    return module_in_package(name, name.unit ? name.unit->package : NULL);
}

Module *module_import(Token name) {
    const void *package = name.unit ? name.unit->package : NULL;
    if (package_resolver) {
        package = package_resolver(package_context, package, name.text);
        if (!package) {
            locate(name);
            fail("could not resolve module '%s'", name.text);
        }
    }
    return module_in_package(name, package);
}

Module *module_builtin(Token name) {
    const void *package;
    if (equal(name.text, "filesystem"))
        package = &filesystem_package;
    else if (equal(name.text, "native"))
        package = &native_package;
    else if (equal(name.text, "console"))
        package = &console_package;
    else if (equal(name.text, "process"))
        package = &process_package;
    else {
        locate(name);
        fail("unknown built-in module '%s'", name.text);
        return NULL;
    }
    Module *module = module_in_package(name, package);
    if (!module->scope_id) {
        if (module_scope_count == UINT_MAX)
            fail("too many package-scoped modules");
        module->scope_id = ++module_scope_count;
    }
    return module;
}

int is_builtin_process_module(Module *module) {
    return module && module->package == &process_package;
}

int is_builtin_native_module(Module *module) {
    return module && module->package == &native_package;
}

Module *imported_module(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        if (entry->qualifier && equal(entry->qualifier, name))
            return entry->module;
    return NULL;
}

Module *selective_module(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        for (ImportSelection *selection = entry->selections; selection; selection = selection->next)
            if (equal(selection->name.text, name))
                return entry->module;
    return NULL;
}

Module *token_module(Token token) {
    return token.qualified ? token.qualified : token.unit ? token.unit->module : entry_module;
}

void require_visible(Token use, int exported) {
    if (exported && use.text[0] == '_') {
        locate(use);
        fail("private name '%s' cannot be public", use.text);
    }
    if (use.qualified && !exported) {
        locate(use);
        fail("'%s.%s' is private to module '%s'", use.qualified->name, use.text, use.qualified->name);
    }
}

static void release_allocations(void) {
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

static void validate_directory(SourceUnit *unit) {
    const char *begin = unit->path, *folder = begin, *end = begin;
    for (const char *cursor = begin; *cursor; ++cursor) {
        if (*cursor == '/' || *cursor == '\\') {
            folder = end == begin ? begin : end + 1;
            end = cursor;
        }
    }
    size_t length = (size_t)(end - folder);
    if (length != strlen(unit->module->name) || strncmp(folder, unit->module->name, length))
        fail("module '%s' must match its source directory", unit->module->name);
}

static Module *parse_source(Vo4Source source, Module *expected, int check_directory,
                            const void *package) {
    for (SourceUnit *unit = units; unit; unit = unit->next)
        if (unit->package == package && equal(unit->path, source.path)) {
            if (expected && unit->module != expected) {
                locate((Token){END, "", 1, source.path});
                fail("expected module '%s', got '%s'", expected->name, unit->module->name);
            }
            return unit->module;
        }
    SourceUnit *unit = allocate(sizeof(*unit));
    unit->path = source.path;
    unit->package = package;
    unit->next = units;
    units = unit;
    Parser parser = {.rest = source.text, .line = 1, .path = source.path, .unit = unit};
    locate((Token){END, "", 1, source.path});
    if (!valid_utf8((const unsigned char *)parser.rest))
        fail("source must be valid UTF-8");
    if (strncmp(parser.rest, "\xef\xbb\xbf", 3) == 0)
        parser.rest += 3;
    parse_program(&parser);
    locate((Token){END, "", 1, source.path});
    if (package_resolver && !unit->module->name[0])
        fail("package source requires a module declaration");
    if (expected && unit->module != expected)
        fail("expected module '%s', got '%s'", expected->name, unit->module->name);
    if (check_directory && unit->module->name[0])
        validate_directory(unit);
    return unit->module;
}

static void install_filesystem_function(Module *module, const char *path, int operation) {
    int writing = operation == BUILTIN_FILE_WRITE;
    int creating = operation == BUILTIN_FILE_CREATE;
    int truncating = operation == BUILTIN_FILE_TRUNCATE;
    int information = operation == BUILTIN_FILE_INFO;
    int create_directory = operation == BUILTIN_DIRECTORY_CREATE;
    int list_directory = operation == BUILTIN_DIRECTORY_LIST;
    int remove_file = operation == BUILTIN_FILE_REMOVE;
    int remove_directory = operation == BUILTIN_DIRECTORY_REMOVE;
    int rename_path = operation == BUILTIN_PATH_RENAME;
    int read_text_all = operation == BUILTIN_FILE_READ_TEXT_ALL;
    int read_text = operation == BUILTIN_FILE_READ_TEXT || read_text_all;
    int write_text = operation == BUILTIN_FILE_WRITE_TEXT;
    int save_text = operation == BUILTIN_FILE_SAVE_TEXT;
    Function *function = allocate(sizeof(*function));
    function->name = (Token){NAME, writing ? "writeAt" : creating ? "createFile" :
                                   truncating ? "truncateFile" : information ? "info" :
                                   create_directory ? "createDirectory" :
                                   remove_file ? "removeFile" :
                                   remove_directory ? "removeDirectory" :
                                   rename_path ? "rename" :
                                   list_directory ? "listDirectory" :
                                   read_text ? "readText" : write_text ? "writeText" :
                                   save_text ? "saveText" : "readAt", 1, path, NULL, module};
    Token info_name = {NAME, "FileInfo", 1, path, NULL, module};
    StructType *info = find_struct(info_name);
    if (!info || !info->defined)
        fail("missing built-in FileInfo type");
    function->type = read_text ? TEXT : information ? info->type :
                     creating || truncating || create_directory || list_directory ||
                     remove_file || remove_directory || rename_path || write_text || save_text ? VOID : INTEGER;
    function->exported = 1;
    function->builtin_file = operation;
    Binding **tail = &function->parameters;
    const Type types[] = {TEXT, rename_path || write_text || save_text ? TEXT : truncating || read_text ? INTEGER : list_directory ? OBJECT : NATIVE_BUFFER_ARG, INTEGER, INTEGER};
    const char *names[] = {rename_path ? "v_source" : "v_path",
                           rename_path ? "v_destination" : write_text || save_text ? "v_text" : truncating ? "v_length" : read_text ? "v_maxBytes" : list_directory ? "s_names" : "v_buffer",
                           list_directory ? "v_maxEntries" : writing ? "v_length" : "v_offset",
                           list_directory ? "v_maxBytes" : "v_offset"};
    for (unsigned i = 0; i < (unsigned)(creating || information || create_directory || remove_file || remove_directory || read_text_all ? 1 :
                                        truncating || rename_path || read_text || write_text || save_text ? 2 : writing || list_directory ? 4 : 3); ++i) {
        *tail = allocate(sizeof(**tail));
        (*tail)->name = names[i];
        (*tail)->type = types[i];
        if (list_directory && i == 1)
            (*tail)->list_type = LIST_VALUE_BASE + TEXT;
        tail = &(*tail)->next;
    }
    function->next = functions;
    functions = function;
}

static void install_filesystem_module(Module *module) {
    static const Vo4Source source = {
        "<builtin.filesystem>",
        "module filesystem; public exception FileError {"
        " string v_operation; int64 v_code; bool v_closeFailed; int64 v_closeCode; }"
        " public enum PathKind { Missing, File, Directory, Other }"
        " public struct FileInfo { bool v_exists; PathKind v_kind; int64 v_size; }"
    };
    parse_source(source, module, 0, &filesystem_package);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_READ_TEXT_ALL);
    install_filesystem_function(module, source.path, BUILTIN_FILE_WRITE_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_SAVE_TEXT);
    install_filesystem_function(module, source.path, BUILTIN_FILE_WRITE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_CREATE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_TRUNCATE);
    install_filesystem_function(module, source.path, BUILTIN_FILE_INFO);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_CREATE);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_LIST);
    install_filesystem_function(module, source.path, BUILTIN_FILE_REMOVE);
    install_filesystem_function(module, source.path, BUILTIN_DIRECTORY_REMOVE);
    install_filesystem_function(module, source.path, BUILTIN_PATH_RENAME);
}

static void install_native_module(Module *module) {
    static const Vo4Source source = {
        "<builtin.native>",
        "module native; public exception NativeStringError {"
        " string v_reason; int64 v_offset; }"
    };
    parse_source(source, module, 0, &native_package);
}

static void install_console_module(Module *module) {
    static const Vo4Source source = {
        "<builtin.console>",
        "module console; public exception ConsoleError {"
        " string v_operation; int64 v_code; int64 v_offset; }"
    };
    parse_source(source, module, 0, &console_package);
    for (int operation = BUILTIN_CONSOLE_READ_LINE; operation <= BUILTIN_CONSOLE_WRITE_ERROR; ++operation) {
        Function *function = allocate(sizeof(*function));
        int writing = operation != BUILTIN_CONSOLE_READ_LINE;
        function->name = (Token){NAME, operation == BUILTIN_CONSOLE_WRITE_ERROR ? "writeError" :
                                      writing ? "write" : "readLine", 1, source.path, NULL, module};
        function->type = writing ? VOID : NULL_TEXT;
        function->exported = 1;
        function->builtin_console = operation;
        if (writing) {
            function->parameters = allocate(sizeof(*function->parameters));
            function->parameters->name = "v_text";
            function->parameters->type = TEXT;
        }
        function->next = functions;
        functions = function;
    }
}

static void install_process_module(Module *module) {
    static const Vo4Source source = {
        "<builtin.process>",
        "module process; public exception ProcessError {"
        " string v_operation; int64 v_code; }"
        " public flags StreamReady { Stdout = 1, Stderr = 2, Stdin = 4, Exit = 8 }"
    };
    parse_source(source, module, 0, &process_package);
    for (int operation = BUILTIN_PROCESS_ARGUMENT_COUNT; operation <= BUILTIN_PROCESS_SET_EXIT_CODE; ++operation) {
        Function *function = allocate(sizeof(*function));
        int indexed = operation == BUILTIN_PROCESS_ARGUMENT_AT;
        int setting = operation == BUILTIN_PROCESS_SET_EXIT_CODE;
        function->name = (Token){NAME, setting ? "setExitCode" : indexed ? "argumentAt" : "argumentCount", 1, source.path, NULL, module};
        function->type = setting ? VOID : indexed ? NULL_TEXT : INTEGER;
        function->exported = 1;
        function->builtin_process = operation;
        if (indexed || setting) {
            function->parameters = allocate(sizeof(*function->parameters));
            function->parameters->name = setting ? "v_code" : "v_index";
            function->parameters->type = INTEGER;
        }
        function->next = functions;
        functions = function;
    }
}

static void check_import_cycles(void) {
    int changed;
    do {
        changed = 0;
        for (Module *module = modules; module; module = module->next) {
            if (module->resolved)
                continue;
            int ready = 1;
            for (SourceUnit *unit = units; unit && ready; unit = unit->next) {
                if (unit->module == module)
                    for (ModuleImport *edge = unit->imports; edge; edge = edge->next)
                        if (!edge->module->resolved) {
                            ready = 0;
                            break;
                        }
            }
            if (ready) {
                module->resolved = 1;
                changed = 1;
            }
        }
    } while (changed);
    for (Module *module = modules; module; module = module->next)
        if (!module->resolved) {
            locate(module->first_use);
            fail("circular import involving module '%s'", module->name);
        }
}

static int generate_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                            Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                            Vo4ResolvePackage resolve, const void *entry_package, void *context,
                            FILE *declarations, FILE *symbols,
                            Vo4ValidateNative validate, void *validation_context, unsigned disabled_features) {
    source_path = count ? sources[0].path : "<input>";
    functions = NULL;
    reset_generics();
    classes = NULL;
    structs = NULL;
    struct_layouts = NULL;
    map_types = NULL;
    vo4_disabled_features = disabled_features;
    modules = NULL;
    units = NULL;
    entry_module = NULL;
    package_resolver = resolve;
    package_context = context;
    module_scope_count = 0;
    line = 1;
    if (setjmp(recovery) != 0) {
        release_allocations();
        return 0;
    }
    if (!count)
        fail("no input files");
    for (size_t i = 0; i < count; i++)
        entry_module = parse_source(sources[i], entry_module, load_module != NULL || load_scoped != NULL,
                                    entry_package);
    entry_module->loaded = !entry_module->name[0] || (!load_module && !load_scoped);
    for (;;) {
        Module *module = modules;
        while (module && module->loaded)
            module = module->next;
        if (!module)
            break;
        if (module->package == &filesystem_package) {
            module->loaded = 1;
            install_filesystem_module(module);
            continue;
        }
        if (module->package == &native_package) {
            module->loaded = 1;
            install_native_module(module);
            continue;
        }
        if (module->package == &console_package) {
            module->loaded = 1;
            install_console_module(module);
            continue;
        }
        if (module->package == &process_package) {
            module->loaded = 1;
            install_process_module(module);
            continue;
        }
        const Vo4Source *files = NULL;
        size_t file_count = 0;
        int loaded = load_scoped ? load_scoped(context, module->package, module->name, &files, &file_count) :
                     load_module ? load_module(context, module->name, &files, &file_count) : 0;
        if (!loaded || !file_count) {
            locate(module->first_use);
            fail("could not load module '%s'", module->name);
        }
        module->loaded = 1;
        for (size_t i = 0; i < file_count; i++)
            parse_source(files[i], module, 1, module->package);
    }
    check_import_cycles();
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
    emit_program(destination, declarations, symbols);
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
                            NULL, NULL, NULL, NULL, 0);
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
                            declarations, symbols, validate, validation_context, disabled_features);
}

int vo4_generate_scoped_project(const Vo4Source *sources, size_t count, FILE *destination, int require_main,
                                const void *entry_package, Vo4ResolvePackage resolve_package,
                                Vo4LoadScopedModule load_module, void *context) {
    if (!entry_package || !resolve_package || !load_module) {
        fputs("invalid package-scoped compiler input\n", stderr);
        return 0;
    }
    return generate_project(sources, count, destination, require_main, NULL, load_module,
                            resolve_package, entry_package, context, NULL, NULL, NULL, NULL, 0);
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
                            validate, validation_context, disabled_features);
}

int vo4_generate_sources(const Vo4Source *sources, size_t count, FILE *output, int require_main) {
    return vo4_generate_project(sources, count, output, require_main, NULL, NULL);
}

int vo4_generate(const char *path, const char *source, FILE *destination, int require_main) {
    Vo4Source input = {path, source};
    return vo4_generate_sources(&input, 1, destination, require_main);
}
