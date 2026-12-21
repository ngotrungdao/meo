#include "compiler_core_internal.h"
#include "standard_packages.h"
#include <limits.h>
#include <string.h>

const char standard_import_redirect = 0;
static Module *modules;
static SourceUnit *units;
static Vo4ResolvePackage package_resolver;
static void *package_context;
static int use_installed_providers;
static unsigned module_scope_count;

/* Each entry's address is its package identity, distinct from user modules. */
typedef struct {
    unsigned disabled_by;
    void (*install)(Module *, const void *);
} BuiltinModule;

static const BuiltinModule builtins[STD_PACKAGE_COUNT] = {
    [STD_FILESYSTEM] = {VO4_DISABLE_FILESYSTEM, compiler_install_filesystem},
    [STD_NATIVE] = {0, compiler_install_native},
    [STD_CONSOLE] = {0, compiler_install_console},
    [STD_PROCESS] = {VO4_DISABLE_PROCESS, compiler_install_process},
    [STD_NET] = {0, compiler_install_net},
};

static Module *module_in_package(Token name, const void *package) {
    for (Module *module = modules; module; module = module->next)
        if ((module->package == package || (package && module->standard_source == package)) &&
            equal(module->name, name.text))
            return module;
    Module *module = allocate(sizeof(*module));
    module->name = name.text;
    module->first_use = name;
    module->package = package;
    if (package) {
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
    if (package && package_resolver) {
        package = package_resolver(package_context, package, name.text);
        if (package == &standard_import_redirect)
            return module_standard(name, 0);
        if (!package) {
            locate(name);
            fail("could not resolve module '%s'", name.text);
        }
    }
    return module_in_package(name, package);
}

static Module *provider_module(Token name, StandardPackage id) {
    if (id == STD_PACKAGE_COUNT) {
        locate(name);
        fail("unknown built-in module '%s'", name.text);
        return NULL;
    }
    const BuiltinModule *package = &builtins[id];
    if (vo4_disabled_features & package->disabled_by) {
        locate(name);
        fail("builtin.%s is not supported on this platform", name.text);
    }
    return module_in_package(name, package);
}

Module *module_builtin(Token name) {
    return provider_module(name, standard_package_named(name.text));
}

/* CLI imports share the installed provider. Embedders with their own
   resolver retain the compiler-only meaning of legacy imports. */
Module *module_standard(Token name, int legacy) {
    locate(name);
    StandardPackage id = standard_package_named(name.text);
    if (id == STD_PACKAGE_COUNT && !legacy)
        fail("unknown standard module 'std.%s'", name.text);
    Module *module = provider_module(name, id);
    if (legacy && !use_installed_providers)
        return module;
    if (!package_resolver)
        fail("import 'std.%s' requires a standard package resolver", name.text);
    char *qualified = allocate(sizeof("std.") + strlen(name.text));
    strcpy(qualified, "std.");
    strcat(qualified, name.text);
    const void *owner = package_resolver(package_context, name.unit->package, qualified);
    if (!owner || (module->standard_source && module->standard_source != owner))
        fail("could not resolve standard module '%s'", qualified);
    if (!module->standard_source) {
        module->standard_source = owner;
        module->loaded = 0;
    }
    return module;
}

/* Only resolved standard providers can declare these bodyless functions. */
static const struct {
    StandardPackage provider;
    const char *name;
    Type result, inputs[2];
} primitives[] = {
    [BUILTIN_CONSOLE_READ_LINE]       = {STD_CONSOLE, "_readLine", NULL_TEXT},
    [BUILTIN_CONSOLE_WRITE]           = {STD_CONSOLE, "_write", VOID, {TEXT, BOOL}},
    [BUILTIN_PROCESS_ARGUMENT_COUNT]  = {STD_PROCESS, "_argumentCount", INTEGER},
    [BUILTIN_PROCESS_ARGUMENT_AT]     = {STD_PROCESS, "_argumentAt", NULL_TEXT, {INTEGER}},
    [BUILTIN_PROCESS_SET_EXIT_CODE]   = {STD_PROCESS, "_setExitCode", VOID, {TYPE_UINT32}},
};

int is_console_primitive(int op) {
    return op != BASIC_NONE && primitives[op].provider == STD_CONSOLE;
}

int basic_primitive_named(Token name) {
    Module *module = token_module(name);
    if (module && module->package)
        for (unsigned i = 1; i < sizeof primitives / sizeof *primitives; ++i)
            if (module->package == &builtins[primitives[i].provider] && equal(name.text, primitives[i].name))
                return (int)i;
    return BASIC_NONE;
}

static void validate_basic_provider(Module *module, StandardPackage provider) {
    /* Generated throws initialize the exception fields positionally. */
    const char *error_name = provider == STD_CONSOLE ? "ConsoleError" : "ProcessError";
    StructType *error = find_struct((Token){NAME, error_name, 0, NULL, NULL, module});
    locate(error && error->defined ? error->name : module->first_use);
    if (!error || !error->exception_type || !error->exported)
        fail("expected public exception std.%s.%s", module->name, error_name);
    Binding *field = error->fields;
    const char *names[] = {"v_operation", "v_code", "v_offset"};
    unsigned count = provider == STD_CONSOLE ? 3 : 2;
    for (unsigned i = 0; i < count; ++i) {
        if (!field || !equal(field->name, names[i]) || field->type != (i ? INTEGER : TEXT))
            fail("invalid std.%s.%s layout", module->name, error_name);
        field = field->next;
    }
    if (field) fail("invalid std.%s.%s layout", module->name, error_name);

    int seen[sizeof primitives / sizeof *primitives] = {0};
    for (Function *fn = functions; fn; fn = fn->next) {
        int op = fn->basic_primitive;
        if (!op || token_module(fn->name) != module) continue;
        locate(fn->name);
        Binding *arg = fn->parameters;
        int valid = !seen[op] && !fn->exported && fn->type == primitives[op].result;
        for (unsigned i = 0; i < 2 && primitives[op].inputs[i]; ++i) {
            if (!arg || arg->named_parameter || arg->type != primitives[op].inputs[i]) {
                valid = 0;
                break;
            }
            arg = arg->next;
        }
        if (!valid || arg) fail("invalid std.%s.%s signature", module->name, fn->name.text);
        seen[op] = 1;
    }
    for (unsigned i = 1; i < sizeof primitives / sizeof *primitives; ++i)
        if (primitives[i].provider == provider && !seen[i]) {
            locate(module->first_use);
            fail("missing std.%s runtime declaration '%s'", module->name, primitives[i].name);
        }
}

int is_builtin_net_module(Module *module) {
    return module && module->package == &builtins[STD_NET];
}

/* A NULL package denotes an unqualified reserved type. A user module
   with a NULL package is still a qualified name, never a reserved type. */
static const struct {
    const char *name;
    const BuiltinModule *package;
    unsigned capabilities;
} runtime_types[] = {
    [RT_NATIVE_BUFFER]   = {"NativeBuffer", NULL, REF_INDEX_READ | REF_INDEX_WRITE},
    [RT_NATIVE_VIEW]     = {"NativeView", NULL, REF_INDEX_READ | REF_INDEX_WRITE},
    [RT_NATIVE_RESOURCE] = {"NativeResource", NULL, REF_RESOURCE_FIELD},
    [RT_NATIVE_CALLBACK] = {"NativeCallback", NULL, 0},
    [RT_CHILD_PROCESS]   = {"ChildProcess", &builtins[STD_PROCESS], 0},
    [RT_UTF8_DECODER]    = {"Utf8Decoder", &builtins[STD_NATIVE], 0},
    [RT_TCP_LISTENER]    = {"TcpListener", &builtins[STD_NET], 0},
    [RT_TCP_STREAM]      = {"TcpStream", &builtins[STD_NET], 0},
};

RuntimeType runtime_type_named(const char *name, Module *module) {
    for (unsigned i = 1; i < sizeof runtime_types / sizeof *runtime_types; ++i) {
        const BuiltinModule *package = runtime_types[i].package;
        if (module ? !package || module->package != package : package != NULL)
            continue;
        if (equal(name, runtime_types[i].name))
            return (RuntimeType)i;
    }
    return RT_NONE;
}

ReferenceTraits runtime_traits(RuntimeType type) {
    if (!type || (unsigned)type >= sizeof runtime_types / sizeof *runtime_types)
        fail("unknown runtime owner type");
    return (ReferenceTraits){REF_RUNTIME, runtime_types[type].name, runtime_types[type].capabilities};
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

Module *compiler_parse_source(Vo4Source source, Module *expected, int check_directory,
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
    if (package && !unit->module->name[0])
        fail("package source requires a module declaration");
    if (expected && unit->module != expected)
        fail("expected module '%s', got '%s'", expected->name, unit->module->name);
    if (check_directory && unit->module->name[0])
        validate_directory(unit);
    return unit->module;
}

static ModuleImport *pending_import(Module *module) {
    for (SourceUnit *unit = units; unit; unit = unit->next)
        if (unit->module == module)
            for (ModuleImport *edge = unit->imports; edge; edge = edge->next)
                if (!edge->module->resolved)
                    return edge;
    return NULL;
}

static void check_import_cycles(void) {
    int changed;
    Module *pending;
    do {
        changed = 0;
        pending = NULL;
        for (Module *module = modules; module; module = module->next) {
            if (module->resolved)
                continue;
            if (pending_import(module)) {
                pending = module;
                continue;
            }
            module->resolved = 1;
            changed = 1;
        }
    } while (changed);
    if (!pending)
        return;

    /* Every remaining module has a pending edge. Walk past any callers
       outside the cycle before reporting the actual import location. */
    for (Module *module = modules; module; module = module->next)
        if (!module->resolved)
            pending = pending_import(pending)->module;
    ModuleImport *edge = pending_import(pending);
    locate(edge->name);
    fail("circular import involving module '%s'", edge->module->name);
}

void compiler_reset_modules(Vo4ResolvePackage resolver, void *context, int installed_providers) {
    modules = NULL;
    units = NULL;
    package_resolver = resolver;
    package_context = context;
    use_installed_providers = installed_providers;
    module_scope_count = 0;
}

SourceUnit *compiler_load_modules(const Vo4Source *sources, size_t count,
                                  Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                                  const void *entry_package, void *context) {
    for (size_t i = 0; i < count; i++)
        entry_module = compiler_parse_source(sources[i], entry_module, load_module != NULL || load_scoped != NULL,
                                             entry_package);
    entry_module->loaded = !entry_module->name[0] || (!load_module && !load_scoped);
    for (;;) {
        Module *module = modules;
        while (module && module->loaded)
            module = module->next;
        if (!module)
            break;
        for (size_t i = 0; i < STD_PACKAGE_COUNT; ++i) {
            if (module->package != &builtins[i])
                continue;
            if (!module->installed) {
                builtins[i].install(module, module->package);
                module->installed = 1;
            }
            module->loaded = !module->standard_source;
            break;
        }
        if (module->loaded)
            continue;
        const Vo4Source *files = NULL;
        size_t file_count = 0;
        const void *owner = module->standard_source ? module->standard_source : module->package;
        int loaded = owner && load_scoped ? load_scoped(package_context, owner, module->name, &files, &file_count) :
                     load_module ? load_module(context, module->name, &files, &file_count) : 0;
        if (!loaded || !file_count) {
            locate(module->first_use);
            fail("could not load module '%s'", module->name);
        }
        module->loaded = 1;
        for (size_t i = 0; i < file_count; i++)
            compiler_parse_source(files[i], module, 1, owner);
    }
    check_import_cycles();
    for (Module *module = modules; module; module = module->next)
        if (module->package == &builtins[STD_CONSOLE])
            validate_basic_provider(module, STD_CONSOLE);
        else if (module->package == &builtins[STD_PROCESS])
            validate_basic_provider(module, STD_PROCESS);
    return units;
}
