#include "compiler_core_internal.h"
#include "standard_packages.h"
#include "../../../driver/common/source_build.h"
#include "frontend/parser_internal.h"
#include "embedded_basic.h"
#include <limits.h>
#include <string.h>

const char standard_import_redirect = 0;
typedef struct DefaultBindingCache {
    Type receiver;
    const char *name;
    Function *target;
    struct DefaultBindingCache *next;
} DefaultBindingCache;
static const char embedded_binding_owner;

/* Source bytes live for one build. The arena owns the checked names. */
enum { DEFAULT_COUNT = sizeof embedded_default_bindings / sizeof *embedded_default_bindings };
void compiler_cursor_modules(MeoCursorQuery *query) {
    for (size_t i = 0; i < sizeof embedded_providers / sizeof *embedded_providers; ++i) {
        const char *name = embedded_providers[i].name;
        char module[256];
        if (snprintf(module, sizeof(module), "std.%s", name) >= (int)sizeof(module)) continue;
        MeoCursorItem item = {.name = module, .kind = "module", .type = "standard module"};
        query->emit(query->context, &item);
    }
}

void compiler_cursor_defaults(MeoCursorQuery *query, Type type) {
    for (size_t i = 0; i < DEFAULT_COUNT; ++i) {
        const EmbeddedDefaultBinding *b = &embedded_default_bindings[i];
        if (b->receiver != type || type == VOID || type == EMBEDDED) continue;
        MeoCursorItem item = {.name = b->name, .kind = "method", .type = type_name(b->result)};
        for (unsigned j = 1; j < b->parameter_count; ++j)
            item.parameters[item.count++] = (MeoCursorParameter){"", type_name(b->parameters[j]), 0};
        query->emit(query->context, &item);
    }
}

typedef struct SinkUnit {
    const char *text;
    const char *symbols[DEFAULT_COUNT];
    struct SinkUnit *next;
} SinkUnit;

/* Private units can be loaded during lowering. Only synchronous sink
   declarations are safe here. Package labels disambiguate equal signatures
   without encoding C names in the index or relying on declaration order. */
static const char *append_declaration(MeoSource source, const EmbeddedDefaultBinding *wanted) {
    Parser p = {.rest = source.text, .line = 1, .path = source.path};
    size_t slot = (size_t)(wanted - embedded_default_bindings);
    for (SinkUnit *unit = meo_context->sink_units; unit; unit = unit->next) {
        if (unit->text != source.text) continue;
        if (!unit->symbols[slot]) fail("missing private binding declaration");
        return unit->symbols[slot];
    }
    SinkUnit *unit = allocate(sizeof(*unit));
    unit->text = source.text;
    advance(&p);
    require(&p, "module");
    require(&p, "text");
    const char *after = p.rest;
    require(&p, ";");
    while (p.token.kind != END) {
        if (!equal(p.token.text, "extern")) fail("expected private extern declaration");
        const char *label = after + strspn(after, " \t\r\n");
        const char prefix[] = "// meo:binding ";
        if (strncmp(label, prefix, sizeof prefix - 1))
            fail("expected a private binding label");
        label += sizeof prefix - 1;
        size_t length = strcspn(label, " \t\r\n");
        const char *end = label + length;
        end += strspn(end, " \t");
        const char *declaration = end + strspn(end, " \t\r\n");
        if ((*end != '\r' && *end != '\n') || declaration != p.rest - strlen("extern"))
            fail("expected a declaration immediately after private binding label");
        const EmbeddedDefaultBinding *binding = NULL;
        for (size_t i = 0; i < DEFAULT_COUNT; ++i) {
            const EmbeddedDefaultBinding *candidate = &embedded_default_bindings[i];
            if (candidate->receiver == TEXT) continue;
            const char *role = candidate->receiver == VOID || candidate->receiver == EMBEDDED
                ? candidate->name : type_name(candidate->receiver);
            if (strlen(role) != length || strncmp(role, label, length)) continue;
            if (unit->symbols[i]) fail("duplicate private binding label '%s'", role);
            binding = candidate;
            break;
        }
        if (!binding) fail("unknown private binding label");
        require(&p, "extern");
        require(&p, "\"C\"");
        require(&p, "atomic_safe");
        require(&p, "c_out");
        require(&p, "string");
        unit->symbols[binding - embedded_default_bindings] = parser_symbol(&p).text;
        require(&p, "(");
        for (unsigned i = 0; i < binding->parameter_count; ++i) {
            if (i) require(&p, ",");
            Type input = binding->parameters[i];
            if (input == TEXT) require(&p, "c_in");
            require(&p, type_name(input));
            parser_symbol(&p);
        }
        require(&p, ")");
        after = p.rest;
        require(&p, ";");
    }
    if (!unit->symbols[slot]) fail("missing private binding declaration");
    unit->next = meo_context->sink_units;
    meo_context->sink_units = unit;
    return unit->symbols[slot];
}

Function *compiler_default_binding(Type receiver, Token method) {
    /* These private namespaces never participate in source method lookup. */
    const char *scope = receiver == VOID ? "template" :
                        receiver == EMBEDDED ? "string_list" : type_name(receiver);
    for (DefaultBindingCache *cached = meo_context->default_bindings; cached; cached = cached->next)
        if (receiver == cached->receiver && equal(method.text, cached->name)) return cached->target;
    const EmbeddedDefaultBinding *embedded = NULL;
    for (size_t i = 0; i < sizeof embedded_default_bindings / sizeof embedded_default_bindings[0]; ++i)
        if (receiver == embedded_default_bindings[i].receiver &&
            equal(method.text, embedded_default_bindings[i].name)) {
            embedded = &embedded_default_bindings[i];
            break;
        }
    if (receiver != TEXT && !embedded) fail("unknown %s operation '%s'", scope, method.text);
    if (!embedded && !meo_context->default_binding_loader) return NULL;
    MeoSource source = {0};
    const void *owner = NULL;
    int status = meo_context->default_binding_loader ?
        meo_context->default_binding_loader(meo_context->package_context, scope, method.text, &source, &owner) : 0;
    int unavailable = status == -2;
    if (unavailable) status = 0;
    else if (status < 0) {
        locate(method);
        fail("cannot load default declaration for %s.%s", scope, method.text);
    }
    if (!status && embedded && meo_context->default_binding_loader && !unavailable) {
        locate(method);
        fail("missing installed default declaration for %s.%s", scope, method.text);
    }
    if (!status && embedded) {
        source = embedded->source;
        owner = &embedded_binding_owner;
    }
    if (!status && !embedded) return NULL;
    const char *symbol = receiver != TEXT ? append_declaration(source, embedded) : method.text;
    Module *module = compiler_parse_source(source, NULL, 0, owner);
    module->default_provider = 1;
    if (!module->native_source) module->native_source = "";
    Token name = {.kind = NAME, .text = symbol, .qualified = module};
    Function *target = find_function(name);
    unsigned parameters = target ? parameter_count(target) : 0;
    if (receiver != TEXT) {
        if (!target || !string_sink_result(target) || !target->atomic_safe ||
            !source_external(target) || parameters != embedded->parameter_count ||
            !target->name.unit || !equal(target->name.unit->path, source.path))
            fail("invalid append declaration for %s.%s", scope, method.text);
    } else if (!target || !target->exported || target->external || target->generic_template ||
        (embedded && target->type != embedded->result) ||
        target->atomic_safe || target->task_body || target->isolate_body ||
        target->stream_wait || !target->body || parameters < 1 || parameters > 4 ||
        target->parameters->type != TEXT ||
        (embedded && parameters != embedded->parameter_count)) {
        locate(target ? target->name : method);
        fail("std.%s string.%s requires its public typed function without unchecked effects", standard_defaults, method.text);
    }
    if (embedded) {
        Binding *parameter = target->parameters;
        for (unsigned i = 0; i < embedded->parameter_count; ++i) {
            if (!parameter || parameter->type != embedded->parameters[i]) {
                locate(target->name);
                fail("std.%s %s.%s has an incompatible parameter", standard_defaults, scope, method.text);
            }
            parameter = parameter->next;
        }
    }
    /* New declarations have no frozen signature. Only plain values can
       use this calling convention. Ownership stays with the normal call. */
    if (!embedded) {
        if (target->type != TEXT && !is_primitive_scalar(target->type)) {
            locate(target->name);
            fail("default method requires a scalar or string result");
        }
        for (Binding *p = target->parameters; p; p = p->next)
            if (p->type != TEXT && !is_primitive_scalar(p->type)) {
                locate(target->name);
                fail("default method requires scalar or string parameters");
            }
    }
    for (Function *f = meo_context->functions; f; f = f->next)
        if (f != target && f->name.unit && f->name.unit->module == module &&
            equal(f->name.text, symbol)) {
            locate(f->name);
            fail("conflicting std.%s %s.%s declaration", standard_defaults, type_name(receiver), method.text);
        }
    DefaultBindingCache *cached = allocate(sizeof(*cached));
    *cached = (DefaultBindingCache){.receiver = receiver, .name = method.text, .target = target,
        .next = meo_context->default_bindings};
    meo_context->default_bindings = cached;
    locate(method);
    return target;
}

void compiler_load_native_source(MeoSourceBuild *build, Module *module,
                                void *context, MeoMarkLinked mark, void *mark_context,
                                MeoUsesSymbol uses) {
    const void *owner = module->standard_source ? module->standard_source : module->package;
    if (!build->load_source(context, owner, module->name, &module->native_source,
                            mark, mark_context, uses)) {
        locate(module->first_use);
        fail("cannot read native.source for module '%s'", module->name);
    }
}

static void select_module_sources(MeoSourceBuild *build) {
    if (!build->load_source) return;
    for (Module *m = meo_context->modules; m; m = m->next) {
        if (m->default_provider || !m->native_used || !m->native_source || *m->native_source) continue;
        const void *owner = m->standard_source ? m->standard_source : m->package;
        compiler_load_native_source(build, m, meo_context->package_context, NULL, (void *)owner, build->uses_symbol);
    }
}

int compiler_uses_helper(void *context, const char *name) {
    for (NativeUse *use = context; use; use = use->next)
        if ((!use->caller || use->caller->reachable) && equal(use->symbol, name)) return 1;
    return 0;
}

static void reject_linked_helper(void *context, const char *name) {
    (void)context;
    fail("std.%s requires an inline implementation for '%s'", standard_defaults, name);
}

static const char *inline_adapter(MeoSourceBuild *build, NativeUse *uses, const void *owner, const char *name) {
    const char *source = NULL;
    if (!owner || !build->load_source(meo_context->package_context, owner, name, &source,
                                     reject_linked_helper, uses, compiler_uses_helper) || !source)
        fail("cannot load std.%s native operations from package '%s'", standard_defaults, name);
    return source;
}

static const char *embedded_adapter(NativeUse *uses, const EmbeddedInput *table, size_t count) {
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

/* Default declarations and explicit imports can share the same inline
   provider. Select it once from live externs, after ordinary modules.
   Its private inputs consume primitives defined by the string runtime. */
const char *compiler_select_sources(MeoSourceBuild *build) {
    select_module_sources(build);
    const void *owner = NULL;
    NativeUse *uses = NULL;
    for (Function *fn = meo_context->functions; fn; fn = fn->next) {
        if (!fn->reachable || !source_external(fn) || !token_module(fn->name)->default_provider) continue;
        /* The loader already validated the package identity for this unit. */
        const void *package = fn->name.unit->package;
        if (build->load_source && owner && owner != package)
            fail("inconsistent default provider identity");
        owner = package;
        NativeUse *entry = allocate(sizeof(*entry));
        *entry = (NativeUse){fn, native_symbol(fn), uses};
        uses = entry;
    }
    if (!uses) return NULL;
    if (!build->load_source)
        return embedded_adapter(uses, embedded_inputs, sizeof embedded_inputs / sizeof *embedded_inputs);
    const char *source = inline_adapter(build, uses, owner, standard_defaults);
    /* Resolve reachable externs through native.select. Several symbols may
       select one private provider. Include its ordered sources only once. */
    typedef struct Provider {
        const void *owner;
        struct Provider *next;
    } Provider;
    Provider *providers = NULL;
    for (NativeUse *use = uses; build->inline_provider && use; use = use->next) {
        const char *name = NULL;
        const void *dep = build->inline_provider(owner, use->symbol, &name);
        if (!dep) fail("std.%s requires missing native helper '%s'", standard_defaults, use->symbol);
        if (dep == owner) continue;
        Provider *seen = providers;
        while (seen && seen->owner != dep) seen = seen->next;
        if (seen) continue;
        Provider *entry = allocate(sizeof(*entry));
        *entry = (Provider){dep, providers};
        providers = entry;
        const char *extra = inline_adapter(build, uses, dep, name);
        size_t n = strlen(source), m = strlen(extra);
        if (n > SIZE_MAX - m - 2) fail("native sources too large");
        char *combined = allocate(n + m + 2);
        memcpy(combined, source, n);
        combined[n] = '\n';
        memcpy(combined + n + 1, extra, m + 1);
        source = combined;
    }
    return source;
}

typedef struct ReadyType {
    Module *module;
    const char *name;
    RuntimeType id;
    Token declaration;
    struct ReadyType *next;
} ReadyType;
static Module *load_readiness(Module *, const char *);

/* Source bytes are immutable. Provider identity belongs to this compilation. */
typedef struct StandardIdentity {
    const char *name;
    const EmbeddedProvider *snapshot;
    struct StandardIdentity *next;
} StandardIdentity;

static const EmbeddedProvider *snapshot_named(const char *name) {
    for (size_t i = 0; i < sizeof embedded_providers / sizeof *embedded_providers; ++i)
        if (equal(name, embedded_providers[i].name)) return &embedded_providers[i];
    return NULL;
}

const char *standard_feature_gate(const char *name) {
    const EmbeddedProvider *entry = snapshot_named(name);
    return entry ? entry->gate : "all";
}

static StandardIdentity *identity_for(const Module *module) {
    for (StandardIdentity *id = meo_context->identities; id; id = id->next)
        if (module->package == id && equal(module->name, id->name)) return id;
    return NULL;
}

static Module *module_in_package(Token name, const void *package) {
    for (Module *module = meo_context->modules; module; module = module->next)
        if ((module->package == package || (package && module->standard_source == package)) &&
            equal(module->name, name.text))
            return module;
    Module *module = allocate(sizeof(*module));
    module->name = name.text;
    module->first_use = name;
    module->package = package;
    if (package) {
        if (meo_context->module_scope_count == UINT_MAX)
            fail("too many package-scoped modules");
        module->scope_id = ++meo_context->module_scope_count;
    }
    module->next = meo_context->modules;
    meo_context->modules = module;
    return module;
}

Module *module_named(Token name) {
    return module_in_package(name, name.unit ? name.unit->package : NULL);
}

Module *module_import(Token name) {
    const void *package = name.unit ? name.unit->package : NULL;
    if (package && meo_context->package_resolver) {
        package = meo_context->package_resolver(meo_context->package_context, package, name.text);
        if (package == &standard_import_redirect)
            return module_standard(name, 0);
        if (!package) {
            locate(name);
            fail("could not resolve module '%s'", name.text);
        }
    }
    Module *module = module_in_package(name, package);
    return load_readiness(module, meo_context->readiness ?
        meo_context->readiness(meo_context->package_context, package, module->name) : NULL);
}

static Module *provider_module(Token name, const EmbeddedProvider *entry) {
    const char *gate = standard_feature_gate(name.text);
    unsigned disabled = equal(gate, "filesystem") ? MEO_DISABLE_FILESYSTEM :
                        equal(gate, "process") ? MEO_DISABLE_PROCESS : 0;
    if (meo_context->disabled_features & disabled) {
        locate(name);
        fail("builtin.%s is not supported on this platform", name.text);
    }
    StandardIdentity *id = meo_context->identities;
    while (id && !equal(name.text, id->name)) id = id->next;
    if (!id) {
        id = allocate(sizeof(*id));
        *id = (StandardIdentity){name.text, entry, meo_context->identities};
        meo_context->identities = id;
    }
    Module *module = module_in_package(name, id);
    module->standard_provider = 1;
    if (equal(name.text, standard_defaults)) module->default_provider = 1;
    return module;
}

Module *module_builtin(Token name) {
    const EmbeddedProvider *entry = snapshot_named(name.text);
    if (!entry) {
        locate(name);
        fail("unknown built-in module '%s'", name.text);
    }
    return provider_module(name, entry);
}

Module *module_standard(Token name, int legacy) {
    locate(name);
    const EmbeddedProvider *entry = snapshot_named(name.text);
    Module *importer = name.unit->module;
    int embedded = !meo_context->use_installed_providers &&
        (!meo_context->package_resolver || legacy || (importer->installed && !importer->standard_source));
    if (!entry && embedded) {
        if (legacy) fail("unknown built-in module '%s'", name.text);
        fail("unknown standard module 'std.%s'", name.text);
    }
    Module *module = provider_module(name, entry);
    if (embedded) {
        module->native_source = entry->includes;
        return load_readiness(module, embedded_readiness(entry));
    }
    if (!meo_context->package_resolver)
        fail("import 'std.%s' requires a standard package resolver", name.text);
    char *qualified = allocate(sizeof("std.") + strlen(name.text));
    strcpy(qualified, "std.");
    strcat(qualified, name.text);
    const void *owner = meo_context->package_resolver(meo_context->package_context, name.unit->package, qualified);
    if (!owner || (module->standard_source && module->standard_source != owner))
        fail("could not resolve standard module '%s'", qualified);
    if (!module->standard_source) {
        module->standard_source = owner;
        module->loaded = 0;
    }
    return load_readiness(module, meo_context->readiness ?
        meo_context->readiness(meo_context->package_context, owner, module->name) : NULL);
}

Module *first_module(void) { return meo_context->modules; }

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
    for (ReadyType *t = meo_context->ready_types; t; t = t->next)
        if (t->id == type) return t;
    return NULL;
}

int ready_owner(RuntimeType type) { return ready_type(type) != NULL; }

RuntimeType runtime_type_named(const char *name, Module *module) {
    if (module) {
        for (ReadyType *t = meo_context->ready_types; t; t = t->next)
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
    for (ReadyOp *op = meo_context->ready_ops; op; op = op->next)
        if (op->module == module && op->symbol && equal(op->symbol, symbol)) return 1;
    return 0;
}

ReadyOp *ready_operation(Module *module, RuntimeType receiver, const char *name) {
    for (ReadyOp *op = meo_context->ready_ops; op; op = op->next)
        if (op->receiver == receiver && (receiver || op->module == module) && equal(op->name, name))
            return op;
    return NULL;
}

static const char *ready_symbol(Parser *p) {
    Token symbol = parser_symbol(p);
    if (!parser_portable_c_name(symbol.text)) {
        locate(symbol);
        fail("expected portable native.readiness symbol");
    }
    return symbol.text;
}

static RuntimeType ready_named(Parser *p, Module *module) {
    Token name = parser_symbol(p);
    RuntimeType type = runtime_type_named(name.text, module);
    if (!type) {
        locate(name);
        fail("unknown native.readiness owner '%s'", name.text);
    }
    return type;
}

/* One grammar and one checked model for source and manifest providers. */
static void parse_readiness(Parser *p, Module *module, int block) {
    if (module->ready_provider) {
        Token first = module->ready_origin;
        locate(p->token);
        fail("duplicate native.readiness provider (first declared at %s:%d)", first.path, first.line);
    }
    module->ready_origin = p->token;
    require(p, "provider");
    module->ready_provider = ready_symbol(p);
    require(p, ";");
    while (take(p, "owner")) {
        Token name = parser_symbol(p);
        require_visible(name, 1);
        if (runtime_type_named(name.text, module)) {
            locate(name);
            fail("duplicate native.readiness owner '%s'", name.text);
        }
        unsigned id = meo_context->ready_types ? (unsigned)meo_context->ready_types->id + 1 : sizeof runtime_types / sizeof *runtime_types;
        if (id > INT_MAX) fail("too many native owners");
        ReadyType *type = allocate(sizeof(*type));
        *type = (ReadyType){module, name.text, (RuntimeType)id, name, meo_context->ready_types};
        meo_context->ready_types = type;
        require(p, ";");
    }
    if (p->token.kind == END || (block && equal(p->token.text, "}")))
        fail("empty native.readiness operations");
    while (p->token.kind != END && !(block && equal(p->token.text, "}"))) {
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
        op->declaration = method;
        if (ready_operation(module, op->receiver, op->name) ||
            (!op->receiver && runtime_type_named(op->name, module))) {
            locate(method);
            fail("duplicate native.readiness operation '%s'", op->name);
        }
        if (op->creates && take(p, "(")) {
            op->typed = 1;
            ReadyParameter **tail = &op->parameters;
            if (!take(p, ")")) {
                do {
                    Type kind = take(p, "int64") ? INTEGER : take(p, "bool") ? BOOL :
                                take(p, "string") ? TEXT : INVALID;
                    if (kind == INVALID)
                        fail("native.readiness factory expects int64, bool or string");
                    if (op->arity == UINT_MAX) fail("too many readiness arguments");
                    ++op->arity;
                    *tail = allocate(sizeof **tail);
                    (*tail)->type = kind;
                    tail = &(*tail)->next;
                } while (take(p, ","));
                require(p, ")");
            }
        }
        if (i == READY_DERIVE) op->creates = ready_named(p, module);
        if (i != READY_CLOSE) op->symbol = ready_symbol(p);
        require(p, ";");
        op->next = meo_context->ready_ops;
        meo_context->ready_ops = op;
    }
    if (block && p->token.kind == END) fail("unterminated readiness block");
}

static Module *load_readiness(Module *module, const char *text) {
    if (!text || (module->ready_provider && !module->ready_origin.unit)) return module;
    Parser parser = {.rest = text, .line = 1, .path = "meo.toml"};
    advance(&parser);
    parse_readiness(&parser, module, 0);
    locate(module->first_use);
    return module;
}

/* Look only at top-level tokens. Strings, comments and templates cannot
   introduce declarations. Keep the common non-provider path allocation-free. */
static void discover_readiness(Parser p) {
    if (!strstr(p.rest, "readiness")) return;
    Module *module = p.unit->module;
    size_t depth = 0;
    while (p.token.kind != END) {
        if (!depth && equal(p.token.text, "extern")) {
            Parser probe = p;
            advance(&probe);
            if (take(&probe, "\"C\"") && take(&probe, "readiness") && take(&probe, "{")) {
                if (!*module->name) fail("readiness requires a named module");
                /* An entry package has no importer to load its metadata. */
                if (!module->ready_provider && meo_context->readiness && p.unit->package)
                    load_readiness(module, meo_context->readiness(meo_context->package_context, p.unit->package, module->name));
                parse_readiness(&probe, module, 1);
                module->ready_begin = p.rest;
                module->ready_end = probe.rest;
                module->ready_end_line = probe.line;
                p = probe;
                advance(&p);
                continue;
            }
        }
        if (equal(p.token.text, "{")) ++depth;
        if (depth && equal(p.token.text, "}")) --depth;
        advance(&p);
    }
}

static ModuleImport *qualifier_binding(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        if (entry->qualifier && equal(entry->qualifier, name))
            return entry;
    return NULL;
}

/* Lookahead and duplicate checks must not create occurrences. */
Module *imported_module(SourceUnit *unit, const char *name) {
    ModuleImport *entry = qualifier_binding(unit, name);
    return entry ? entry->module : NULL;
}

Module *resolve_import_qualifier(SourceUnit *unit, Token qualifier) {
    ModuleImport *entry = qualifier_binding(unit, qualifier.text);
    if (entry && entry->explicit_alias)
        semantic_observe(MEO_SEMANTIC_ALIAS_REFERENCE, &qualifier, INVALID, entry, NULL);
    return entry ? entry->module : NULL;
}

Module *selective_module(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        for (ImportSelection *selection = entry->selections; selection; selection = selection->next)
            if (equal(selection->name.text, name))
                return entry->module;
    return NULL;
}

Module *token_module(Token token) {
    return token.qualified ? token.qualified : token.unit ? token.unit->module : meo_context->entry_module;
}

void require_visible(Token use, int exported) {
    if (exported && meo_private_name(use.text)) {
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

typedef struct PendingSource {
    Parser parser;
    struct PendingSource *next;
} PendingSource;

typedef struct {
    PendingSource *head, *last;
} SourceQueue;

static Module *parse_source(MeoSource source, Module *expected, int check_directory,
                            const void *package, SourceQueue *queue) {
    for (SourceUnit *unit = meo_context->units; unit; unit = unit->next)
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
    unit->next = meo_context->units;
    meo_context->units = unit;
    locate((Token){END, "", 1, source.path});
    unit->file = source_register(source.path, source.text);
    Parser parser = {.rest = source.text, .line = 1, .path = source.path, .unit = unit,
                     .file = unit->file, .base = source.text};
    if (strncmp(parser.rest, "\xef\xbb\xbf", 3) == 0)
        parser.rest += 3;
    advance(&parser);
    parser_headers(&parser);
    discover_readiness(parser);
    if (queue) {
        PendingSource *pending = allocate(sizeof *pending);
        pending->parser = parser;
        if (queue->last) queue->last->next = pending;
        else queue->head = pending;
        queue->last = pending;
    } else {
        locate(parser.token);
        parser_declarations(&parser);
    }
    locate((Token){END, "", 1, source.path});
    if (package && !unit->module->name[0])
        fail("package source requires a module declaration");
    if (expected && unit->module != expected)
        fail("expected module '%s', got '%s'", expected->name, unit->module->name);
    if (check_directory && unit->module->name[0])
        validate_directory(unit);
    return unit->module;
}

Module *compiler_parse_source(MeoSource source, Module *expected, int check_directory,
                              const void *package) {
    return parse_source(source, expected, check_directory, package, NULL);
}

static ModuleImport *pending_import(Module *module) {
    for (SourceUnit *unit = meo_context->units; unit; unit = unit->next)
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
        for (Module *module = meo_context->modules; module; module = module->next) {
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
    for (Module *module = meo_context->modules; module; module = module->next)
        if (!module->resolved)
            pending = pending_import(pending)->module;
    ModuleImport *edge = pending_import(pending);
    locate(edge->name);
    fail("circular import involving module '%s'", edge->module->name);
}

static void bind_error_adapter(Module *module) {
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

NativeConversion native_conversion_name(const char *name) {
    for (unsigned i = 1; i < sizeof conversion_names / sizeof *conversion_names; ++i)
        if (equal(name, conversion_names[i])) return (NativeConversion)i;
    return NATIVE_NO_CONVERSION;
}

NativeConversion resolve_native_conversion(Expression *e, RuntimeType runtime, Type type) {
    if (e->conversion) return e->conversion;
    NativeConversion op = native_conversion_name(e->token.text);
    if (!op || (op == NATIVE_BOUNDED_COPY
                ? runtime != RT_NATIVE_RESOURCE && !is_native_pointer(type)
                : runtime != RT_NATIVE_BUFFER))
        return NATIVE_NO_CONVERSION;

    /* Explicit imports have finished loading. An implicit operation needs
       only the private adapter and its exception, never the decoder. */
    Token name = e->token;
    name.text = standard_conversions;
    Module *provider = module_builtin(name);
    if (!provider->loaded) {
        compiler_parse_source(snapshot_named(standard_conversions)->api, provider, 0, provider->package);
        provider->installed = provider->loaded = provider->resolved = 1;
        bind_error_adapter(provider);
        validate_pending_layouts();
        locate(e->token);
    }
    e->conversion_provider = provider;
    e->conversion = op;
    return op;
}

SourceUnit *compiler_load_modules(const MeoSource *sources, size_t count,
                                  MeoLoadModule load_module, MeoLoadScopedModule load_scoped,
                                  const void *entry_package, void *context) {
    /* Finish the import graph and bind every owner before parsing a
       caller, including earlier units in the provider's own module. */
    SourceQueue queue = {0};
    for (size_t i = 0; i < count; i++)
        meo_context->entry_module = parse_source(sources[i], meo_context->entry_module, load_module != NULL || load_scoped != NULL,
                                    entry_package, &queue);
    meo_context->entry_module->loaded = !meo_context->entry_module->name[0] || (!load_module && !load_scoped);
    for (;;) {
        Module *module = meo_context->modules;
        while (module && module->loaded) module = module->next;
        if (!module)
            break;
        StandardIdentity *id = identity_for(module);
        if (id) {
            module->installed = 1;
            if (!module->standard_source) {
                const EmbeddedProvider *entry = id->snapshot;
                if (!entry) fail("missing embedded module '%s'", module->name);
                if (entry->api.text)
                    parse_source(entry->api, module, 0, module->package, &queue);
                if (module->native_source)
                    for (const MeoSource *unit = entry->units; unit->text; ++unit)
                        parse_source(*unit, module, 0, module->package, &queue);
                module->loaded = 1;
            }
        }
        if (module->loaded)
            continue;
        const MeoSource *files = NULL;
        size_t file_count = 0;
        const void *owner = module->standard_source ? module->standard_source : module->package;
        int loaded = owner && load_scoped ? load_scoped(meo_context->package_context, owner, module->name, &files, &file_count) :
                     load_module ? load_module(context, module->name, &files, &file_count) : 0;
        if (!loaded || !file_count) {
            locate(module->first_use);
            fail("could not load module '%s'", module->name);
        }
        module->loaded = 1;
        for (size_t i = 0; i < file_count; i++)
            parse_source(files[i], module, 1, owner, &queue);
    }
    SemanticObserver *observer = meo_context->semantic_observer;
    meo_context->semantic_observer = NULL;
    for (PendingSource *item = queue.head; item; item = item->next)
        parser_predeclare_callables(item->parser);
    meo_context->semantic_observer = observer;
    for (PendingSource *item = queue.head; item; item = item->next) {
        locate(item->parser.token);
        parser_declarations(&item->parser);
    }
    check_import_cycles();
    for (ReadyType *t = meo_context->ready_types; t; t = t->next) {
        Token name = {.kind = NAME, .qualified = t->module, .text = t->name};
        StructType *value = find_struct(name);
        if (find_class(name) || (value && value->defined) || find_function(name)) {
            locate(t->declaration);
            fail("native.readiness owner '%s' conflicts with a declaration", t->name);
        }
    }
    for (ReadyOp *op = meo_context->ready_ops; op; op = op->next) {
        if (op->receiver) continue;
        Token name = {.kind = NAME, .qualified = op->module, .text = op->name};
        StructType *value = find_struct(name);
        if (!find_function(name) && !find_class(name) && !(value && value->defined)) continue;
        locate(op->declaration);
        fail("native.readiness factory '%s' conflicts with a declaration", op->name);
    }
    for (Module *module = meo_context->modules; module; module = module->next) {
        StandardIdentity *id = identity_for(module);
        if ((!id || !equal(id->name, standard_conversions)) && !module->ready_provider) continue;
        bind_error_adapter(module);
    }
    return meo_context->units;
}
