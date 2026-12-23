#include "compiler_core_internal.h"
#include "standard_packages.h"
#include "driver/common/source_build.h"
#include "frontend/parser_internal.h"
#include "embedded_basic.h"
#include <limits.h>
#include <string.h>

const char standard_import_redirect = 0;
static Module *modules;
static SourceUnit *units;
static Vo4ResolvePackage package_resolver;
static void *package_context;
static int use_installed_providers;
static int (*default_binding_loader)(void *, const char *, const char *, Vo4Source *, const void **,
                                     const char **);
static Function *default_contains;
static const char *default_contains_runtime;
static const char embedded_binding_owner;

void compiler_set_default_binding_loader(int (*load)(void *, const char *, const char *,
                                                     Vo4Source *, const void **,
                                                     const char **)) {
    default_binding_loader = load;
}

Function *compiler_default_string_binding(Token method, const char **runtime) {
    int is_contains = equal(method.text, "contains");
    int is_trim = equal(method.text, "trim") || equal(method.text, "trimSpace");
    int legacy = is_contains || is_trim;
    if (is_contains && default_contains) {
        *runtime = default_contains_runtime;
        return default_contains;
    }
    if (!legacy && !default_binding_loader) return NULL;
    Vo4Source source = {0};
    const void *owner = NULL;
    const char *selected_runtime = NULL;
    int status = default_binding_loader ?
        default_binding_loader(package_context, "string", method.text, &source, &owner,
                               &selected_runtime) : 0;
    if (status < 0) {
        locate(method);
        fail("cannot load default declaration for string.contains");
    }
    if (!status && legacy) {
        source = is_contains ? embedded_contains_binding :
            equal(method.text, "trim") ? embedded_trim_binding : embedded_trimSpace_binding;
        owner = &embedded_binding_owner;
        selected_runtime = is_contains ? embedded_contains_runtime :
            equal(method.text, "trim") ? embedded_trim_runtime : embedded_trimSpace_runtime;
    }
    if (!status && !legacy) return NULL;
    Module *module = compiler_parse_source(source, NULL, 0, owner);
    Token name = {.kind = NAME, .text = method.text, .qualified = module};
    Function *target = find_function(name);
    unsigned parameters = target ? parameter_count(target) : 0;
    if (!target || !target->exported || target->external || target->generic_template ||
        target->type != (is_trim ? TEXT : BOOL) || target->atomic_safe || target->task_body || target->isolate_body ||
        target->stream_wait || !target->body || parameters < 1 || parameters > 4 ||
        target->parameters->type != TEXT ||
        (is_contains && (parameters != 2 || target->parameters->next->type != TEXT)) ||
        (is_trim && parameters != 1)) {
        locate(target ? target->name : method);
        fail("std.text string.%s requires its public typed function without unchecked effects", method.text);
    }
    if (!legacy && (parameters != 2 || target->parameters->next->type != TEXT ||
        target->body->kind != RETURN || target->body->next || !target->body->value ||
        target->body->value->kind != LITERAL || target->body->value->token.kind != NAME ||
        !(equal(target->body->value->token.text, "true") ||
          equal(target->body->value->token.text, "false")))) {
        locate(target->name);
        fail("pilot string binding '%s' requires a literal bool return", method.text);
    }
    for (Function *f = functions; f; f = f->next)
        if (f != target && f->name.unit && f->name.unit->module == module &&
            equal(f->name.text, method.text)) {
            locate(f->name);
            fail("conflicting std.text string.%s declaration", method.text);
        }
    if (is_contains) {
        default_contains = target;
        default_contains_runtime = selected_runtime;
    }
    *runtime = selected_runtime;
    return target;
}

void compiler_select_sources(Vo4SourceBuild *build) {
    if (!build->load_source) return;
    for (Module *m = modules; m; m = m->next) {
        if (!m->native_used || !m->native_source || *m->native_source) continue;
        const void *owner = m->standard_source ? m->standard_source : m->package;
        if (!build->load_source(package_context, owner, m->name, &m->native_source, NULL, (void *)owner, build->uses_symbol)) {
            locate(m->first_use);
            fail("cannot read native.source for module '%s'", m->name);
        }
    }
}

int compiler_uses_helper(void *context, const char *name) {
    for (NativeUse *use = context; use; use = use->next)
        if ((!use->caller || use->caller->reachable) && equal(use->symbol, name)) return 1;
    return 0;
}

/* Method syntax needs only the native implementation, without adding
   an import, pulling in the Vo4 API or exposing any names to the user. */
static void reject_linked_helper(void *context, const char *name) {
    (void)context;
    fail("std.text requires an inline implementation for '%s'", name);
}

static const char *text_adapter(Vo4SourceBuild *build, NativeUse *uses, const void *owner, const char *name) {
    const char *source = NULL;
    if (!owner || !build->load_source(package_context, owner, name, &source,
                                     reject_linked_helper, uses, compiler_uses_helper) || !source)
        fail("cannot load std.text native operations from package '%s'", name);
    return source;
}

static const char *embedded_adapter(NativeUse *uses, const EmbeddedText *table, size_t count) {
    size_t size = 1;
    for (size_t i = 0; i < count; ++i) size += strlen(table[i].source);
    char *result = allocate(size);
    result[0] = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *const *names = table[i].symbols;
        if (*names) {
            while (*names && !compiler_uses_helper(uses, *names)) ++names;
            if (!*names) continue;
        }
        strcat(result, table[i].source);
    }
    return result;
}

const char *compiler_text_source(Vo4SourceBuild *build, NativeUse *uses, const char **case_source) {
    if (!build->load_source) {
        if (case_source) *case_source = embedded_adapter(uses, embedded_text_case, sizeof embedded_text_case / sizeof *embedded_text_case);
        return embedded_adapter(uses, embedded_text, sizeof embedded_text / sizeof *embedded_text);
    }
    const void *owner = package_resolver(package_context, NULL, "std.text");
    const char *source = text_adapter(build, uses, owner, "text");
    if (case_source) {
        const void *dep = package_resolver(package_context, owner, "textcase");
        *case_source = text_adapter(build, uses, dep, "textcase");
    }
    return source;
}

static unsigned module_scope_count;
const char *(*compiler_readiness)(void *, const void *, const char *);
typedef struct ReadyType {
    Module *module;
    const char *name;
    RuntimeType id;
    struct ReadyType *next;
} ReadyType;
static ReadyType *ready_types;
static ReadyOp *ready_ops;
static Module *load_readiness(Module *, const char *);

/* Each entry's address is its package identity, distinct from user modules. */
typedef struct {
    unsigned disabled_by;
} BuiltinModule;

static const BuiltinModule builtins[STD_PACKAGE_COUNT] = {
    [STD_FILESYSTEM] = {VO4_DISABLE_FILESYSTEM},
    [STD_PROCESS] = {VO4_DISABLE_PROCESS},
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
    Module *module = module_in_package(name, package);
    return load_readiness(module, compiler_readiness ?
        compiler_readiness(package_context, package, module->name) : NULL);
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
    /* A source-only host has one snapshot for both spellings. Never fall
       back to it after a resolver or an installed provider fails. */
    Module *importer = name.unit->module;
    if (!use_installed_providers &&
        (!package_resolver || legacy || (importer->installed && !importer->standard_source))) {
        module->native_source = embedded_includes[id];
        return load_readiness(module, embedded_readiness[id]);
    }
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
    return load_readiness(module, compiler_readiness ?
        compiler_readiness(package_context, owner, module->name) : NULL);
}

Module *first_module(void) { return modules; }

static const struct {
    const char *name;
    unsigned capabilities;
} runtime_types[] = {
    [RT_NATIVE_BUFFER]   = {"NativeBuffer", REF_INDEX_READ | REF_INDEX_WRITE},
    [RT_NATIVE_VIEW]     = {"NativeView", REF_INDEX_READ | REF_INDEX_WRITE},
    [RT_NATIVE_RESOURCE] = {"NativeResource", REF_RESOURCE_FIELD},
    [RT_NATIVE_CALLBACK] = {"NativeCallback", 0},
};

static ReadyType *ready_type(RuntimeType type) {
    if ((unsigned)type < sizeof runtime_types / sizeof *runtime_types) return NULL;
    for (ReadyType *t = ready_types; t; t = t->next)
        if (t->id == type) return t;
    return NULL;
}

int ready_owner(RuntimeType type) { return ready_type(type) != NULL; }

RuntimeType runtime_type_named(const char *name, Module *module) {
    if (module) {
        for (ReadyType *t = ready_types; t; t = t->next)
            if (module == t->module && equal(name, t->name)) return t->id;
    } else {
        for (size_t i = 1; i < sizeof runtime_types / sizeof *runtime_types; ++i)
            if (equal(name, runtime_types[i].name)) return (RuntimeType)i;
    }
    return RT_NONE;
}

ReferenceTraits runtime_traits(RuntimeType type) {
    ReadyType *owner = ready_type(type);
    if (owner) return (ReferenceTraits){REF_RUNTIME, owner->name, 0};
    if (!type || (unsigned)type >= sizeof runtime_types / sizeof *runtime_types)
        fail("unknown runtime owner type");
    return (ReferenceTraits){REF_RUNTIME, runtime_types[type].name, runtime_types[type].capabilities};
}

int ready_declares(Module *module, const char *symbol) {
    for (ReadyOp *op = ready_ops; op; op = op->next)
        if (op->module == module && op->symbol && equal(op->symbol, symbol)) return 1;
    return 0;
}

ReadyOp *ready_operation(Module *module, RuntimeType receiver, const char *name) {
    for (ReadyOp *op = ready_ops; op; op = op->next)
        if (op->receiver == receiver && (receiver || op->module == module) && equal(op->name, name))
            return op;
    return NULL;
}

static const char *ready_symbol(Parser *p) {
    Token symbol = parser_symbol(p);
    if (!parser_portable_c_name(symbol.text)) fail("expected portable native.readiness symbol");
    return symbol.text;
}

static RuntimeType ready_named(Parser *p, Module *module) {
    Token name = parser_symbol(p);
    RuntimeType type = runtime_type_named(name.text, module);
    if (!type) fail("unknown native.readiness owner '%s'", name.text);
    return type;
}

/* Bind before parsing the importer, so ordinary storage restrictions apply
   even in generic bodies and forward declarations. All state is per build. */
static Module *load_readiness(Module *module, const char *text) {
    if (!text || module->ready_provider) return module;
    Parser parser = {.rest = text, .line = 1, .path = "vo4.toml"};
    Parser *p = &parser;
    advance(p);
    require(p, "provider");
    module->ready_provider = ready_symbol(p);
    require(p, ";");
    while (take(p, "owner")) {
        Token name = parser_symbol(p);
        require_visible(name, 1);
        if (runtime_type_named(name.text, module)) fail("duplicate native.readiness owner '%s'", name.text);
        unsigned id = ready_types ? (unsigned)ready_types->id + 1 : sizeof runtime_types / sizeof *runtime_types;
        if (id > INT_MAX) fail("too many native owners");
        ReadyType *type = allocate(sizeof(*type));
        *type = (ReadyType){module, name.text, (RuntimeType)id, ready_types};
        ready_types = type;
        require(p, ";");
    }
    if (p->token.kind == END) fail("empty native.readiness operations");
    while (p->token.kind != END) {
        static const char *const shapes[] = {"open","openWait","derive","query","close","read","write"};
        unsigned i = 0;
        while (i < sizeof shapes / sizeof *shapes && !take(p, shapes[i])) ++i;
        if (i == sizeof shapes / sizeof *shapes) fail("unknown native.readiness operation '%s'", p->token.text);
        ReadyOp *op = allocate(sizeof(*op));
        op->module = module;
        op->shape = (ReadyShape)i;
        RuntimeType type = ready_named(p, module);
        if (i == READY_OPEN || i == READY_OPEN_WAIT) op->creates = type;
        else op->receiver = type;
        Token method = parser_symbol(p);
        require_visible(method, 1);
        op->name = method.text;
        if (ready_operation(module, op->receiver, op->name) ||
            (!op->receiver && runtime_type_named(op->name, module)))
            fail("duplicate native.readiness operation '%s'", op->name);
        if (i == READY_DERIVE) op->creates = ready_named(p, module);
        if (i != READY_CLOSE) op->symbol = ready_symbol(p);
        require(p, ";");
        op->next = ready_ops;
        ready_ops = op;
    }
    locate(module->first_use);
    return module;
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
    default_binding_loader = NULL;
    default_contains = NULL;
    default_contains_runtime = NULL;
    module_scope_count = 0;
    compiler_readiness = NULL;
    ready_types = NULL;
    ready_ops = NULL;
}

SourceUnit *compiler_load_modules(const Vo4Source *sources, size_t count,
                                  Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                                  const void *entry_package, void *context) {
    for (size_t i = 0; i < count; i++)
        entry_module = compiler_parse_source(sources[i], entry_module, load_module != NULL || load_scoped != NULL,
                                             entry_package);
    entry_module->loaded = !entry_module->name[0] || (!load_module && !load_scoped);
    for (;;) {
        /* An implicit conversion can precede a transitive std.native import.
           Let explicit providers resolve before parsing the source-only fallback. */
        Module *module = modules, *fallback = NULL;
        for (; module; module = module->next) {
            if (module->loaded) continue;
            if (module->package != &builtins[STD_NATIVE] || module->standard_source)
                break;
            fallback = module;
        }
        if (!module) module = fallback;
        if (!module)
            break;
        for (size_t i = 0; i < STD_PACKAGE_COUNT; ++i) {
            if (module->package != &builtins[i])
                continue;
            if (!module->installed) {
                module->installed = 1;
                if (!module->standard_source && embedded_providers[i].text)
                    compiler_parse_source(embedded_providers[i], module, 0, module->package);
                if (!module->standard_source && module->native_source && embedded_implementations[i].text)
                    compiler_parse_source(embedded_implementations[i], module, 0, module->package);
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
    for (ReadyType *t = ready_types; t; t = t->next) {
        Token name = {.kind = NAME, .qualified = t->module, .text = t->name};
        StructType *value = find_struct(name);
        if (find_class(name) || (value && value->defined) || find_function(name)) {
            locate(t->module->first_use);
            fail("native.readiness owner '%s' conflicts with a declaration", t->name);
        }
    }
    for (ReadyOp *op = ready_ops; op; op = op->next)
        if (!op->receiver && find_function((Token){.kind = NAME, .qualified = op->module, .text = op->name})) {
            locate(op->module->first_use);
            fail("native.readiness factory '%s' conflicts with a declaration", op->name);
        }
    for (Module *module = modules; module; module = module->next) {
        if (module->package != &builtins[STD_NATIVE] && !module->ready_provider) continue;
        Token name = {.kind = NAME, .text = "raiseRuntimeError", .qualified = module};
        Function *fn = find_function_with_arity(name, 2);
        if (!fn || fn->exported || fn->external || fn->generic_template || fn->type != VOID ||
            fn->parameters->type != TEXT || fn->parameters->next->type != INTEGER ||
            !fn->body || fn->body->kind != THROW || fn->body->next) {
            locate(fn ? fn->name : module->first_use);
            fail("expected private void %s%s.raiseRuntimeError(string, int64) with a single throw",
                 module->standard_source || module->native_source ? "std." : "", module->name);
        }
        /* Error construction must never reenter a provider or suspend. */
        Expression *payload = fn->body->value;
        if (payload->kind != CALL)
            fail("runtime error adapter must throw an exception constructor");
        for (Expression *arg = payload->arguments; arg; arg = arg->next) {
            if (arg->kind == LITERAL) continue;
            if (arg->kind == VARIABLE && (equal(arg->token.text, fn->parameters->name) ||
                equal(arg->token.text, fn->parameters->next->name))) continue;
            locate(arg->token);
            fail("runtime error adapter expects only parameters or literals");
        }
        module->raise_error = fn;
    }
    return units;
}
