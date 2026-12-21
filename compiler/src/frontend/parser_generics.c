#include "parser_generic_internal.h"
#include <stdio.h>
#include <string.h>

static int same_type_arguments(TypeArgument *left, TypeArgument *right);

int same_collection_referent(Token left, Token right) {
    if (!same_declaration_name(left, right))
        return 0;
    if (left.generic_type == right.generic_type)
        return 1;
    if (!left.generic_type || !right.generic_type)
        return 0;
    return same_type_arguments(left.generic_type->arguments, right.generic_type->arguments);
}

static GenericClass *generic_classes;
static GenericStruct *generic_structs;
static Specialization *struct_specializations;

int generic_type_parts(Type type, Class *class_type, Token *name, TypeArgument **arguments) {
    StructType *structure = class_type ? NULL : struct_for_type(base_value_type(type));
    if (structure && structure->endpoint_message) {
        *name = (Token){NAME, structure->sender ? "Sender" : "Receiver"};
        *arguments = structure->endpoint_message;
        return 1;
    }
    Specialization *entry = class_type ? class_type->generic_instance :
                            structure ? structure->generic_instance : NULL;
    if (!entry)
        return 0;
    *name = entry->name;
    *arguments = entry->arguments;
    return 1;
}

/* Structs and callable aliases share a budget, as do classes and
   interfaces, and functions and methods. Cache hits never consume it. */
enum { SPECIALIZATION_LIMIT = 1024 };
typedef enum { VALUE_INSTANCE, CLASS_INSTANCE, FUNCTION_INSTANCE, INSTANCE_KINDS } InstanceKind;
static unsigned counts[INSTANCE_KINDS];
static int specializations_sealed;
static Specialization *active;

typedef struct PendingCall {
    Expression *call;
    Specialization *parent;
    struct PendingCall *next;
} PendingCall;

static GenericTypeUse *type_uses;
static GenericTypeUse **type_use_tail, **next_type_use;
static GenericFunction *generics;
static PendingCall *generic_calls, **generic_call_tail, **next_generic_call;

Specialization *set_specialization_context(Specialization *entry) {
    Specialization *previous = active;
    active = entry;
    return previous;
}

void seal_specializations(void) {
    specializations_sealed = 1;
}

int generic_method_named(const char *name) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (generic->signature.function.generic_template && equal(generic->name.text, name))
            return 1;
    return 0;
}
int parser_starts_generic(Parser *p);
Function *parser_generic(Parser *p, int exported, Class *owner, StructType *structure,
                               int static_method, int protected_member);
static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int iterable);

void reset_generics(void) {
    generics = NULL;
    generic_classes = NULL;
    generic_structs = NULL;
    struct_specializations = NULL;
    memset(counts, 0, sizeof counts);
    active = NULL;
    type_uses = NULL;
    next_type_use = type_use_tail = &type_uses;
    generic_calls = NULL;
    next_generic_call = generic_call_tail = &generic_calls;
    specializations_sealed = 0;
    parser_reset_generic_constraints();
}

GenericStruct *parser_find_generic_struct(Token name);
GenericClass *parser_find_generic_class(Token name);
void parser_function_body(Parser *p, Function *function, int abstract_method);

Token parser_collection_referent(Parser *p) {
    TypeArgument *argument = parser_current_type_argument(p);
    if (!argument) {
        Token name = parser_named_type(p);
        return parser_generic_suffix(p, name);
    }
    if (argument->type != OBJECT || argument->list_type || !argument->class_type)
        fail("collection object type must be a class");
    Token name = argument->unresolved_name.text ? argument->unresolved_name : argument->class_type->name;
    if (!argument->unresolved_name.text && argument->class_type->generic_instance) {
        Specialization *entry = argument->class_type->generic_instance;
        GenericTypeUse *use = allocate(sizeof(*use));
        *use = (GenericTypeUse){.name = entry->name, .arguments = entry->arguments,
                                .type = argument->class_type};
        name = entry->name;
        name.generic_type = use;
    }
    advance(p);
    return name;
}

static Token register_generic_type(Token name, TypeArgument *arguments) {
    name = inferred_type_use(name, arguments);
    *type_use_tail = name.generic_type;
    type_use_tail = &name.generic_type->next;
    return name;
}

Token parser_generic_suffix(Parser *p, Token name) {
    if (!equal(p->token.text, "<"))
        return name;
    TypeArgument *arguments = parser_type_list(p, 0);
    if (p->generic_signature_probe) {
        /* A signature pattern does not instantiate a type using dummy arguments. */
        name.generic_type = allocate(sizeof(*name.generic_type));
        return name;
    }
    return register_generic_type(name, arguments);
}

void parser_type_arguments(Parser *p, Expression *call) {
    call->type_arguments = parser_type_list(p, 1);
    if (!p->generic_signature_probe) {
        PendingCall *pending = allocate(sizeof(*pending));
        pending->call = call;
        pending->parent = active;
        *generic_call_tail = pending;
        generic_call_tail = &pending->next;
    }
}

void parser_callable_alias(Parser *p, int exported) {
    Token name = parser_name(p, 0);
    require_visible(name, exported);
    StructType *callable = find_struct(name);
    if ((callable && callable->defined) || find_class(name) || find_function(name) ||
        parser_find_generic_class(name) || parser_find_generic_struct(name) ||
        generic_function_export(name) >= 0)
        fail("duplicate type or function '%s'", name.text);
    if (equal(p->token.text, "<")) {
        GenericStruct *generic = allocate(sizeof(*generic));
        generic->name = name;
        generic->exported = exported;
        generic->callable = 1;
        generic->parameters = parse_type_parameters(p, ANY_CONSTRAINT, 0);
        require(p, "=");
        generic->body = *p;
        generic->next = generic_structs;
        generic_structs = generic;
        take(p, "weak");
        if (!parser_skip_type(p))
            fail("expected callable result type");
        require(p, "Function");
        require(p, "(");
        if (!take(p, ")")) {
            do {
                take(p, "weak");
                if (!parser_skip_type(p))
                    fail("expected callable parameter type");
            } while (take(p, ","));
            require(p, ")");
        }
        require(p, ";");
        return;
    }
    callable = intern_struct(name);
    callable->name = name;
    callable->exported = exported;
    require(p, "=");
    parser_callable_signature(p, callable);
}

static GenericFunction *find_generic(Token name) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (!generic->signature.function.generic_template &&
            same_declaration_name(generic->name, name))
            return generic;
    return NULL;
}

GenericSignature *generic_signature(Token name) {
    GenericFunction *generic = find_generic(name);
    return generic ? &generic->signature : NULL;
}

int generic_function_export(Token name) {
    GenericFunction *generic = find_generic(name);
    return generic ? generic->exported : -1;
}

int parser_starts_generic(Parser *p) {
    Parser probe = *p;
    take(&probe, "weak");
    int result = parser_skip_type(&probe) && probe.token.kind == NAME;
    if (result)
        advance(&probe);
    locate(p->token);
    return result && equal(probe.token.text, "<");
}

static void skip_balanced(Parser *p, const char *open, const char *close) {
    require(p, open);
    unsigned depth = 1;
    while (depth) {
        if (p->token.kind == END)
            fail("expected '%s' in generic function", close);
        parser_check_disabled_collection(p);
        /* Generic bodies are parsed after module loading; resources are strong locals. */
        if (equal(p->token.text, "NativeResource") || equal(p->token.text, "writeUtf8")) {
            Token builtin = p->token;
            builtin.text = "native";
            module_builtin(builtin);
        }
        if (equal(p->token.text, open))
            depth++;
        if (equal(p->token.text, close))
            depth--;
        advance(p);
    }
}

static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int iterable) {
    require(p, "<");
    TypeParameter *parameters = NULL;
    TypeParameter **tail = &parameters;
    do {
        Token name = parser_name(p, 0);
        for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
            if (equal(parameter->name.text, name.text)) {
                locate(name);
                fail("duplicate type parameter '%s'", name.text);
            }
        require(p, ":");
        *tail = allocate(sizeof(**tail));
        (*tail)->name = name;
        TypeConstraint **constraint_tail = &(*tail)->constraints;
        Token first = p->token;
        do {
            TypeConstraint *constraint = allocate(sizeof(*constraint));
            constraint->bound = *p;
            if (iterable && take(p, "iterable")) {
                if ((*tail)->constraints)
                    fail("iterable must be the only source constraint");
                require(p, "<");
                (*tail)->item_name = parser_name(p, 0);
                require(p, ">");
                if (equal(p->token.text, "&"))
                    fail("iterable must be the only source constraint");
                constraint->constraint = OBJECT_CONSTRAINT;
            } else {
                constraint->constraint = take_builtin_constraint(p);
            }
            if (!constraint->constraint) {
                if (!parser_skip_type(p))
                    fail("expected a class or interface constraint");
                constraint->constraint = OBJECT_CONSTRAINT;
                constraint->named_bound = 1;
            }
            (*tail)->capabilities |= constraint->constraint;
            *constraint_tail = constraint;
            constraint_tail = &constraint->next;
        } while (take(p, "&"));
        unsigned facts = implied_constraints((*tail)->capabilities);
        (*tail)->capabilities = facts;
        if ((facts & OBJECT_CONSTRAINT) && (facts & VALUE_CONSTRAINT)) {
            locate(name);
            fail("type parameter '%s' cannot combine object and value constraints", name.text);
        }
        /* A struct parameter supplies a copyable value, never an owner. */
        if (required && !(facts & required)) {
            locate(first);
            fail("expected '%s', got '%s'", builtin_constraint(required)->name,
                 first.text);
        }
        normalize_constraints(*tail);
        tail = &(*tail)->next;
    } while (take(p, ","));
    require(p, ">");
    for (TypeParameter *source = parameters; source; source = source->next) {
        if (!source->item_name.text) continue;
        unsigned index = 0;
        for (TypeParameter *item = parameters; item; item = item->next) {
            ++index;
            if (!item->item_name.text && equal(item->name.text, source->item_name.text))
                source->iterable_item = index;
        }
        if (!source->iterable_item)
            fail("iterable requires a separate element type parameter");
    }
    parser_register_bounds(parameters, p->type_parameters);
    return parameters;
}

GenericClass *parser_find_generic_class(Token name) {
    for (GenericClass *generic = generic_classes; generic; generic = generic->next)
        if (same_declaration_name(generic->name, name))
            return generic;
    return NULL;
}

int generic_class_export(Token name) {
    GenericClass *generic = parser_find_generic_class(name);
    return generic ? generic->exported : -1;
}

int generic_interface_export(Token name) {
    GenericClass *generic = parser_find_generic_class(name);
    return generic && generic->interface_type ? generic->exported : -1;
}

void parser_generic_class(Parser *p, Token name, int exported, int interface_type,
                                int abstract_class) {
    if (parser_find_generic_class(name) || find_class(name))
        fail("duplicate %s '%s'", interface_type ? "interface" : "class", name.text);
    GenericClass *generic = allocate(sizeof(*generic));
    generic->name = name;
    generic->exported = exported;
    generic->interface_type = interface_type;
    generic->abstract_class = abstract_class;
    generic->parameters = parse_type_parameters(p, ANY_CONSTRAINT, 0);
    generic->body = *p;
    generic->next = generic_classes;
    generic_classes = generic;
    if (!interface_type && take(p, "extends") && !parser_skip_type(p))
        fail("expected a base class type");
    if (!interface_type && take(p, "implements")) {
        do {
            if (!parser_skip_type(p))
                fail("expected an interface type");
        } while (take(p, ","));
    }
    if (take(p, "iterates") && !parser_skip_type(p))
        fail("expected an iterator class");
    take(p, "indexed");
    skip_balanced(p, "{", "}");
}

GenericStruct *parser_find_generic_struct(Token name) {
    for (GenericStruct *generic = generic_structs; generic; generic = generic->next)
        if (same_declaration_name(generic->name, name))
            return generic;
    return NULL;
}

int generic_struct_export(Token name) {
    GenericStruct *generic = parser_find_generic_struct(name);
    return generic ? generic->exported : -1;
}

/* Validate ownership on the template itself. Specialized bodies still go
   through the normal struct parser and full field and layout checks. */
static void scan_generic_struct_body(Parser *p, GenericStruct *generic) {
    TypeParameter *outer = generic->parameters;
    GenericSignature *signature = generic->constructor_signature = allocate(sizeof(*signature));
    signature->function.name = generic->name;
    signature->function.exported = generic->exported;
    signature->result_pattern = allocate(sizeof(TypePattern));
    signature->result_pattern->name = generic->name;
    TypePattern **part = &signature->result_pattern->arguments;
    Binding **field_tail = &signature->function.parameters;
    for (TypeParameter *arg = outer; arg; arg = arg->next) {
        *part = allocate(sizeof(TypePattern));
        (*part)->parameter = ++signature->type_count;
        part = &(*part)->next;
    }
    TypeParameter *saved = p->type_parameters;
    unsigned previous_count = p->generic_inference_count;
    p->type_parameters = outer;
    p->generic_inference_count = signature->type_count;
    require(p, "{");
    while (!take(p, "}")) {
        if (take(p, "constructor")) {
            generic->constructor_parameters = allocate(sizeof(Parser));
            *generic->constructor_parameters = *p;
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else if (parser_starts_generic(p)) {
            take(p, "weak");
            parser_skip_type(p);
            parser_name(p, 0);
            TypeParameter *parameters = parse_type_parameters(p, ANY_CONSTRAINT, 0);
            for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
                for (TypeParameter *enclosing = outer; enclosing; enclosing = enclosing->next)
                    if (equal(parameter->name.text, enclosing->name.text)) {
                        locate(parameter->name);
                        fail("method type parameter '%s' conflicts with enclosing type parameter",
                             parameter->name.text);
                    }
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else if (parser_starts_method(p)) {
            take(p, "weak");
            parser_skip_type(p);
            parser_name(p, 0);
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else {
            /* Parse the shape without instantiating collection elements or
               nested types. Concrete fields use parser_struct_body below. */
            parser_check_disabled_collection(p);
            int collection = parser_starts_collection(p);
            TypePattern *type = parser_type_pattern(p, 0);
            Token field = parser_name(p, 0);
            int value = parser_has_prefix(field.text, 'v');
            Binding *parameter = allocate(sizeof(*parameter));
            parameter->name = field.text;
            parameter->type_pattern = type;
            parameter->type_parameter = type->parameter;
            parameter->type = value ? INTEGER : WEAK;
            *field_tail = parameter;
            field_tail = &parameter->next;
            int weak = parser_has_prefix(field.text, 'w');
            int embedded = parser_has_prefix(field.text, 'e');
            locate(field);
            if (embedded && !collection)
                fail("struct fields cannot own class instances; use a weak reference instead");
            if ((collection && !weak && !embedded) ||
                (!collection && !value && !weak) || (weak && (type->parameter || type->nullable)) ||
                type_of(type->name.text) == VOID)
                fail("invalid generic struct field '%s': expected a value, weak reference or copyable collection",
                     field.text);
            require(p, ";");
        }
    }
    p->type_parameters = saved;
    p->generic_inference_count = previous_count;
}

/* A typed destination can supply a constructor tuple only for the
   identical declaration. Explicit constructor arguments always win. */
Token contextual_constructor(Token name, Token destination) {
    if (!name.generic_type && destination.generic_type &&
        same_declaration_name(name, destination))
        name.generic_type = destination.generic_type;
    return name;
}

Token inferred_type_use(Token name, TypeArgument *arguments) {
    GenericTypeUse *use = allocate(sizeof(*use));
    use->name = name;
    use->arguments = arguments;
    use->parent = active;
    name.generic_type = use;
    return name;
}

static TypeArgument *signature_placeholders(TypeParameter *parameters) {
    TypeArgument *head = NULL, **tail = &head;
    for (TypeParameter *p = parameters; p; p = p->next) {
        *tail = allocate(sizeof(**tail));
        (*tail)->type = (p->capabilities & OBJECT_CONSTRAINT) ? OBJECT : INTEGER;
        tail = &(*tail)->next;
    }
    return head;
}

GenericSignature *generic_struct_signature(Token name) {
    GenericStruct *generic = parser_find_generic_struct(name);
    if (!generic || generic->callable)
        return NULL;
    if (generic->constructor_parameters) {
        Parser parser = *generic->constructor_parameters;
        parser.generic_signature_probe = 1;
        parser.type_arguments = signature_placeholders(generic->parameters);
        Function *constructor = &generic->constructor_signature->function;
        constructor->parameters = NULL;
        parser_function_parameters(&parser, constructor);
        generic->constructor_parameters = NULL;
    }
    return generic->constructor_signature;
}

void parser_struct(Parser *p, int exported) {
    Token name = parser_name(p, 0);
    require_visible(name, exported);
    StructType *structure = find_struct(name);
    if (parser_find_generic_struct(name) || (structure && structure->defined))
        fail("duplicate struct '%s'", name.text);
    if (equal(p->token.text, "<")) {
        GenericStruct *generic = allocate(sizeof(*generic));
        generic->name = name;
        generic->exported = exported;
        generic->parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 0);
        generic->body = *p;
        generic->next = generic_structs;
        generic_structs = generic;
        scan_generic_struct_body(p, generic);
        return;
    }
    structure = intern_struct(name);
    structure->exported = exported;
    structure->name = name;
    parser_struct_body(p, structure);
}

void validate_generic_struct_names(void) {
    for (GenericStruct *generic = generic_structs; generic; generic = generic->next) {
        Token name = generic->name;
        if (find_class(name) || parser_find_generic_class(name) || find_function(name) ||
            find_generic(name) || equal(name.text, "print")) {
            locate(name);
            fail("generic struct '%s' conflicts with another declaration", name.text);
        }
    }
}

TypeParameter *parser_combined_type_parameters(TypeParameter *method, TypeParameter *outer) {
    if (!outer)
        return method;
    TypeParameter *combined = NULL, **tail = &combined;
    for (TypeParameter *parameter = method; parameter; parameter = parameter->next) {
        *tail = allocate(sizeof(**tail));
        **tail = *parameter;
        (*tail)->next = NULL;
        tail = &(*tail)->next;
    }
    *tail = outer;
    return combined;
}

TypeArgument *parser_combined_type_arguments(TypeArgument *method, TypeArgument *outer) {
    if (!outer)
        return method;
    TypeArgument *combined = NULL, **tail = &combined;
    for (TypeArgument *argument = method; argument; argument = argument->next) {
        *tail = allocate(sizeof(**tail));
        **tail = *argument;
        (*tail)->next = NULL;
        tail = &(*tail)->next;
    }
    *tail = outer;
    return combined;
}

Function *parser_generic(Parser *p, int exported, Class *owner, StructType *structure,
                               int static_method, int protected_member) {
    GenericFunction *generic = allocate(sizeof(*generic));
    generic->outer_parameters = p->type_parameters;
    generic->outer_arguments = p->type_arguments;
    unsigned previous_inference_count = p->generic_inference_count;
    int previous_signature_probe = p->generic_signature_probe;
    generic->result = *p;
    take(p, "weak");
    parser_skip_type(p);
    generic->name = parser_name(p, 0);
    if (!owner && !structure)
        require_visible(generic->name, exported);
    if (!owner && !structure && (equal(generic->name.text, "main") || equal(generic->name.text, "print")))
        fail("reserved generic function name '%s'", generic->name.text);
    if (!owner && !structure && find_generic(generic->name))
        fail("duplicate generic function '%s'", generic->name.text);
    generic->exported = exported;
    generic->next = generics;
    generics = generic;
    generic->parameters = parse_type_parameters(p, ANY_CONSTRAINT, !owner && !structure);
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        for (TypeParameter *outer = generic->outer_parameters; outer; outer = outer->next)
            if (equal(parameter->name.text, outer->name.text)) {
                locate(parameter->name);
                fail("method type parameter '%s' conflicts with enclosing type parameter",
                     parameter->name.text);
            }
        generic->signature.type_count++;
    }
    generic->body = *p;
    /* Signature placeholders preserve weak bindings and nullable value
       patterns without resolving any concrete type arguments yet. */
    TypeArgument *placeholders = signature_placeholders(generic->parameters);
    Parser result = generic->result;
    result.type_parameters = parser_combined_type_parameters(generic->parameters, generic->outer_parameters);
    result.type_arguments = parser_combined_type_arguments(placeholders, generic->outer_arguments);
    result.generic_signature_probe = 1;
    result.generic_inference_count = generic->signature.type_count;
    GenericSignature *signature = &generic->signature;
    signature->function.name = generic->name;
    signature->function.exported = exported;
    signature->function.owner = owner;
    signature->function.struct_owner = structure;
    signature->function.static_method = static_method;
    signature->function.protected_member = protected_member;
    signature->function.generic_template = owner || structure;
    signature->function.abstract_method = owner && owner->interface_type;
    int weak_result = take(&result, "weak");
    signature->result_parameter = parser_inference_parameter_index(&result);
    if (signature->result_parameter) {
        TypeParameter *parameter = generic->parameters;
        for (unsigned i = 1; i < signature->result_parameter; ++i)
            parameter = parameter->next;
        signature->numeric_result_parameter = !!(parameter->capabilities & NUMERIC_CONSTRAINT);
    }
    Parser pattern = result;
    signature->result_pattern = parser_type_pattern(&pattern, 0);
    locate(result.token);
    if (weak_result) {
        signature->function.type = WEAK;
        signature->function.result_class_name =
            parser_weak_result(&result, &signature->function.result_class);
    } else {
        signature->function.type = parser_type(&result);
    }
    p->type_parameters = result.type_parameters;
    p->type_arguments = result.type_arguments;
    p->generic_signature_probe = 1;
    p->generic_inference_count = generic->signature.type_count;
    parser_function_parameters(p, &signature->function);
    unsigned index = 0;
    for (TypeParameter *source = generic->parameters; source; source = source->next) {
        ++index;
        if (!source->iterable_item) continue;
        int used = 0;
        for (Binding *b = signature->function.parameters; b; b = b->next) {
            if (b->type_parameter != index || b->type != WEAK) continue;
            b->iterable_item = source->iterable_item;
            used = 1;
        }
        if (!used || signature->result_parameter == index)
            fail("iterable source requires a weak parameter and cannot be the result");
    }
    if (signature->function.abstract_method)
        require(p, ";");
    else if (structure)
        signature->function.body = parser_block(p, 0);
    else
        skip_balanced(p, "{", "}");
    p->type_parameters = generic->outer_parameters;
    p->type_arguments = generic->outer_arguments;
    p->generic_signature_probe = previous_signature_probe;
    p->generic_inference_count = previous_inference_count;
    return &signature->function;
}

/* A value type can be reserved before its argument names resolve. */
static int same_type_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right) {
        if (left->type && right->type) {
            if (left->type != right->type || left->class_type != right->class_type ||
                left->list_type != right->list_type)
                return 0;
        } else if (left->unresolved_name.text && right->unresolved_name.text) {
            if (!same_collection_referent(left->unresolved_name, right->unresolved_name))
                return 0;
        } else {
            TypeArgument *unresolved = left->type ? right : left;
            TypeArgument *resolved = left->type ? left : right;
            if (!unresolved->unresolved_name.text)
                return 0;
            /* Comparing keys must never intern another specialization. */
            StructType *value = struct_for_type(resolved->type);
            if (!value && !resolved->class_type)
                return 0;
            Token name = value ? value->name : resolved->class_type->name;
            GenericTypeUse instance = {0};
            if (generic_type_parts(resolved->type, resolved->class_type, &name, &instance.arguments))
                name.generic_type = &instance;
            if (!same_collection_referent(unresolved->unresolved_name, name))
                return 0;
        }
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

/* The parent is the first request that created this instance. Walk
   backwards without allocating even when the compiler budget is exhausted. */
static void specialization_limit(InstanceKind kind, Token use, Specialization *parent) {
    static const char *const labels[] = {"generic struct", "generic class", "generic"};
    char chain[512] = "";
    size_t used = 0;
    for (unsigned i = 0; parent && i < 8; ++i, parent = parent->parent) {
        int n = snprintf(chain + used, sizeof chain - used, " <- %.36s#%u",
                         parent->name.text, parent->id);
        if (n < 0 || (size_t)n >= sizeof chain - used)
            break;
        used += (size_t)n;
    }
    locate(use);
    fail("%s specialization limit exceeded (%d) while expanding '%s'%s%s",
         labels[kind], SPECIALIZATION_LIMIT, use.text, chain, parent ? " <- ..." : "");
}

/* Classes and functions have declaration-local caches. Forward struct
   references share a module-qualified cache until their templates exist. */
static Specialization *specialization(Specialization **entries, InstanceKind kind,
                                      Token name, Token use, TypeArgument *arguments,
                                      Specialization *parent) {
    for (Specialization *entry = *entries; entry; entry = entry->next)
        if (same_declaration_name(entry->name, name) &&
            same_type_arguments(entry->arguments, arguments))
            return entry;
    if (specializations_sealed)
        fail("internal error: late specialization of '%s'", name.text);
    if (counts[kind] >= SPECIALIZATION_LIMIT)
        specialization_limit(kind, use, parent);
    Specialization *entry = allocate(sizeof(*entry));
    entry->name = name;
    entry->arguments = arguments;
    entry->id = ++counts[kind];
    entry->parent = parent;
    entry->next = *entries;
    *entries = entry;
    return entry;
}

static Token specialization_name(Token name, unsigned id) {
    size_t length = strlen(name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", name.text, id);
    name.text = symbol;
    return name;
}

/* Reserve the value type while parsing, before its template or imported
   module is necessarily available. All spellings of the same tuple reuse it. */
StructType *intern_generic_struct(GenericTypeUse *use) {
    if (use->structure)
        return use->structure;
    Token name = use->name;
    GenericStruct *generic = parser_find_generic_struct(name);
    TypeParameter *parameter = generic ? generic->parameters : NULL;
    for (TypeArgument *argument = use->arguments; argument; argument = argument->next) {
        if (argument->unresolved_name.text && !argument->type &&
            generic && (!generic->callable || (parameter && !(parameter->capabilities & OBJECT_CONSTRAINT))))
            argument->type = intern_struct(argument->unresolved_name)->type;
        if (parameter)
            parameter = parameter->next;
    }
    Specialization *entry = specialization(&struct_specializations, VALUE_INSTANCE,
                                            name, name, use->arguments, use->parent);
    if (entry->result.structure)
        return use->structure = entry->result.structure;
    Token synthetic = specialization_name(name, entry->id);
    synthetic.qualified = token_module(name);
    StructType *structure = intern_struct(synthetic);
    structure->external_use = (Token){0};
    entry->result.structure = structure;
    structure->generic_instance = entry;
    return use->structure = structure;
}

StructType *resolve_generic_struct(GenericTypeUse *use) {
    Token name = use->name;
    GenericStruct *generic = parser_find_generic_struct(name);
    locate(name);
    if (!generic)
        fail("unknown generic struct '%s'", name.text);
    require_visible(name, generic->exported);
    StructType *structure = intern_generic_struct(use);
    parser_validate_type_arguments(name, generic->parameters, use->arguments);
    if (structure->defined)
        return structure;

    Specialization *previous = set_specialization_context(structure->generic_instance);
    parser_check_named_bounds(name, generic->parameters, use->arguments, NULL, NULL);
    const char *symbol = structure->name.text;
    structure->name = generic->name;
    structure->name.text = symbol;
    structure->exported = generic->exported;
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->callable)
        parser_callable_signature(&body, structure);
    else
        parser_struct_body(&body, structure);
    active = previous;
    return structure;
}

Class *resolve_generic_class(GenericTypeUse *use) {
    if (use->type)
        return use->type;
    Token name = use->name;
    locate(name);
    GenericClass *generic = parser_find_generic_class(name);
    if (!generic)
        fail("unknown generic class '%s'", name.text);
    require_visible(name, generic->exported);
    parser_validate_type_arguments(name, generic->parameters, use->arguments);
    Specialization *entry = specialization(&generic->specializations, CLASS_INSTANCE,
                                            generic->name, name, use->arguments, use->parent);
    if (entry->result.class_type)
        return use->type = entry->result.class_type;
    Class *class_type = allocate(sizeof(*class_type));
    entry->result.class_type = class_type;
    class_type->name = specialization_name(generic->name, entry->id);
    class_type->generic_instance = entry;
    class_type->interface_type = generic->interface_type;
    class_type->abstract_class = generic->abstract_class;
    class_type->exported = generic->exported;
    Class **tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = use->type = class_type;
    Specialization *previous = set_specialization_context(entry);

    parser_check_named_bounds(name, generic->parameters, use->arguments, NULL, NULL);
    Parser body = generic->body;
    body.type_parameters = generic->parameters;
    body.type_arguments = use->arguments;
    locate(body.token);
    if (generic->interface_type)
        parser_interface_body(&body, class_type);
    else {
        body.generic_class_body = 1;
        parser_class_body(&body, class_type);
    }
    active = previous;
    return class_type;
}

static Function *specialize_generic(Expression *call, TypeArgument *arguments, GenericFunction *generic) {
    locate(call->token);
    if (!generic)
        fail("unknown generic function '%s'", call->token.text);
    if (specializations_sealed)
        fail("internal error: unresolved generic call '%s' during lowering", call->token.text);
    if (!generic->signature.function.generic_template)
        require_visible(call->token, generic->exported);
    parser_validate_type_arguments(call->token, generic->parameters, arguments);
    Specialization *entry = specialization(&generic->specializations, FUNCTION_INSTANCE,
                                            generic->name, call->token, arguments, active);
    if (entry->result.function)
        return call->specialization = entry->result.function;
    Function *function = allocate(sizeof(*function));
    entry->result.function = call->specialization = function;
    function->name = generic->name;
    function->exported = generic->exported;
    function->owner = generic->signature.function.owner;
    function->struct_owner = generic->signature.function.struct_owner;
    function->static_method = generic->signature.function.static_method;
    function->protected_member = generic->signature.function.protected_member;
    function->mutates_receiver = generic->signature.function.mutates_receiver;
    function->generic_origin = &generic->signature.function;
    function->generic_instance = entry;
    function->abstract_method = generic->signature.function.abstract_method;
    if (function->abstract_method)
        function->virtual_root = function;
    Function **tail = &functions;
    while (*tail)
        tail = &(*tail)->next;
    *tail = function;
    Specialization *previous = set_specialization_context(entry);
    parser_check_named_bounds(call->token, generic->parameters, arguments,
                              generic->outer_parameters, generic->outer_arguments);

    Parser result = generic->result;
    result.type_parameters = parser_combined_type_parameters(generic->parameters, generic->outer_parameters);
    result.type_arguments = parser_combined_type_arguments(arguments, generic->outer_arguments);
    locate(result.token);
    if (take(&result, "weak")) {
        function->type = WEAK;
        function->result_class_name = parser_weak_result(&result, &function->result_class);
        if (!function->result_class)
            function->result_class = require_class(function->result_class_name);
    } else {
        function->type = parser_type(&result);
    }
    Parser body = generic->body;
    body.type_parameters = result.type_parameters;
    body.type_arguments = result.type_arguments;
    locate(body.token);
    parser_function_body(&body, function, function->abstract_method);
    locate(function->name);
    for (Binding *binding = function->parameters; binding; binding = binding->next)
        resolve_parameter(function, binding);
    active = previous;
    return function;
}

Function *specialize_call(Expression *call, TypeArgument *arguments) {
    return specialize_generic(call, arguments, find_generic(call->token));
}

GenericFunction *parser_generic_method_template(Function *method) {
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (&generic->signature.function == method && method->generic_template)
            return generic;
    return NULL;
}

GenericSignature *generic_method_signature(Function *method) {
    GenericFunction *generic = parser_generic_method_template(method);
    return generic ? &generic->signature : NULL;
}

Function *specialize_method_call(Expression *call, Function *method, TypeArgument *arguments) {
    GenericFunction *generic = parser_generic_method_template(method);
    if (generic)
        return specialize_generic(call, arguments, generic);
    fail("unknown generic method '%s'", call->token.text);
    return NULL;
}

void specialize_functions(void) {
    /* Parsing a specialization can append explicit calls to the work list. */
    while (*next_type_use || *next_generic_call) {
        if (*next_type_use) {
            GenericTypeUse *use = *next_type_use;
            next_type_use = &use->next;
            if (use->structure || parser_find_generic_struct(use->name))
                resolve_generic_struct(use);
            else
                resolve_generic_class(use);
        } else {
            PendingCall *pending = *next_generic_call;
            next_generic_call = &pending->next;
            Expression *call = pending->call;
            Specialization *previous = set_specialization_context(pending->parent);
            if (parser_find_generic_struct(call->token))
                call->token = register_generic_type(call->token, call->type_arguments);
            else
                specialize_call(call, call->type_arguments);
            active = previous;
        }
    }
}

