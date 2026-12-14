#include "parser_generic_internal.h"
#include <stdio.h>
#include <string.h>

int same_collection_referent(Token left, Token right) {
    if (token_module(left) != token_module(right) || !equal(left.text, right.text))
        return 0;
    if (!left.generic_type || !right.generic_type)
        return left.generic_type == right.generic_type;
    TypeArgument *a = left.generic_type->arguments, *b = right.generic_type->arguments;
    while (a && b) {
        if (a->class_type && b->class_type) {
            if (a->class_type != b->class_type)
                return 0;
                
        } else if (a->class_type || b->class_type) {
            Class *resolved = a->class_type ? a->class_type : b->class_type;
            Token name = a->class_type ? b->unresolved_name : a->unresolved_name;
            if (!name.text || !same_collection_referent(resolved->name, name))
                return 0;
        } else if (a->unresolved_name.text || b->unresolved_name.text) {
            if (!a->unresolved_name.text || !b->unresolved_name.text ||
                !same_collection_referent(a->unresolved_name, b->unresolved_name))
                return 0;
        } else if (a->type != b->type) {
            return 0;
        }
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}

static GenericClass *generic_classes;
static GenericStruct *generic_structs;
static StructSpecialization *struct_specializations;
int generic_type_parts(Type type, Class *class_type, Token *name, TypeArgument **arguments) {
    if (class_type) {
        for (GenericClass *generic = generic_classes; generic; generic = generic->next) {
            for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next) {
                if (entry->type == class_type) {
                    *name = generic->name;
                    *arguments = entry->arguments;
                    return 1;
                }
            }
        }
    } else {
        StructType *structure = struct_for_type(base_value_type(type));
        for (StructSpecialization *entry = struct_specializations; entry; entry = entry->next) {
            if (entry->structure == structure) {
                *name = entry->name;
                *arguments = entry->arguments;
                return 1;
            }
        }
    }
    return 0;
}

static unsigned struct_specialization_count;
static GenericTypeUse *type_uses;
static GenericTypeUse **type_use_tail, **next_type_use;
static unsigned class_specialization_count;
static GenericFunction *generics;
Token parser_generic_suffix(Parser *p, Token name);
static Expression *generic_calls;
static Expression **generic_call_tail, **next_generic_call;
static unsigned specialization_count;
int parser_starts_generic(Parser *p);
Function *parser_generic(Parser *p, int exported, Class *owner, StructType *structure,
                               int static_method, int protected_member);
static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int function_constraints);

void reset_generics(void) {
    generics = NULL;
    generic_classes = NULL;
    generic_structs = NULL;
    struct_specializations = NULL;
    struct_specialization_count = 0;
    type_uses = NULL;
    next_type_use = type_use_tail = &type_uses;
    class_specialization_count = 0;
    generic_calls = NULL;
    next_generic_call = generic_call_tail = &generic_calls;
    specialization_count = 0;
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
    if (argument->type != OBJECT || !argument->class_type)
        fail("collection object type must be a class");
    Token name = argument->unresolved_name.text ? argument->unresolved_name : argument->class_type->name;
    if (!argument->unresolved_name.text && argument->class_type->generic_instance) {
        for (GenericClass *generic = generic_classes; generic; generic = generic->next) {
            for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next) {
                if (entry->type == argument->class_type) {
                    GenericTypeUse *use = allocate(sizeof(*use));
                    *use = (GenericTypeUse){.name = generic->name, .arguments = entry->arguments,
                                            .type = argument->class_type};
                    name = generic->name;
                    name.generic_type = use;
                }
            }
        }
    }
    advance(p);
    return name;
}

static Token register_generic_type(Token name, TypeArgument *arguments) {
    GenericTypeUse *use = allocate(sizeof(*use));
    use->name = name;
    use->arguments = arguments;
    *type_use_tail = use;
    type_use_tail = &use->next;
    name.generic_type = use;
    return name;
}

Token parser_generic_suffix(Parser *p, Token name) {
    if (!equal(p->token.text, "<"))
        return name;
    TypeArgument *arguments = parser_type_list(p);
    if (p->generic_signature_probe) {
        /* A signature pattern does not instantiate a type using dummy arguments. */
        name.generic_type = allocate(sizeof(*name.generic_type));
        return name;
    }
    return register_generic_type(name, arguments);
}

void parser_type_arguments(Parser *p, Expression *call) {
    call->type_arguments = parser_type_list(p);
    if (!p->generic_signature_probe) {
        *generic_call_tail = call;
        generic_call_tail = &call->next_generic_call;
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
        generic->parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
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
            token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
            return generic;
    return NULL;
}

GenericSignature *generic_signature(Token name) {
    GenericFunction *generic = find_generic(name);
    return generic ? &generic->signature : NULL;
}

int has_generic_functions(void) {
    return generics != NULL;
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

static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int function_constraints) {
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
        int has_value = 0, has_unmanaged = 0, has_plain_value = 0;
        do {
            TypeConstraint *constraint = allocate(sizeof(*constraint));
            constraint->bound = *p;
            if (take(p, "object"))
                constraint->constraint = OBJECT_CONSTRAINT;
            else if (take(p, "value"))
                constraint->constraint = VALUE_CONSTRAINT;
            else if (take(p, "unmanaged"))
                constraint->constraint = UNMANAGED_CONSTRAINT;
            else if (take(p, "numeric"))
                constraint->constraint = NUMERIC_CONSTRAINT;
            else if (take(p, "integer"))
                constraint->constraint = INTEGER_CONSTRAINT;
            else if (take(p, "hashable"))
                constraint->constraint = HASHABLE_CONSTRAINT;
            else {
                if (!parser_skip_type(p))
                    fail("expected a class or interface constraint");
                constraint->constraint = OBJECT_CONSTRAINT;
                constraint->named_bound = 1;
                parser_register_bound_declaration(constraint);
            }
            if (constraint->constraint == OBJECT_CONSTRAINT)
                (*tail)->object_constraint = 1;
            else {
                has_value = 1;
                if (constraint->constraint == UNMANAGED_CONSTRAINT)
                    has_unmanaged = 1;
                if (constraint->constraint == VALUE_CONSTRAINT ||
                    constraint->constraint == HASHABLE_CONSTRAINT)
                    has_plain_value = 1;
            }
            *constraint_tail = constraint;
            constraint_tail = &constraint->next;
        } while (take(p, "&"));
        if ((*tail)->object_constraint && has_value) {
            locate(name);
            fail("type parameter '%s' cannot combine object and value constraints", name.text);
        }
        if ((required == OBJECT_CONSTRAINT && !(*tail)->object_constraint) ||
            (required == UNMANAGED_CONSTRAINT && !has_unmanaged) ||
            (required == VALUE_CONSTRAINT && !function_constraints &&
             !(*tail)->object_constraint && !has_plain_value)) {
            locate(first);
            fail("expected '%s', got '%s'", required == OBJECT_CONSTRAINT ? "object" :
                 required == UNMANAGED_CONSTRAINT ? "unmanaged" : "value", first.text);
        }
        tail = &(*tail)->next;
    } while (take(p, ","));
    require(p, ">");
    return parameters;
}

GenericClass *parser_find_generic_class(Token name) {
    for (GenericClass *generic = generic_classes; generic; generic = generic->next)
        if (token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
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
    generic->parameters = parse_type_parameters(p, interface_type ? VALUE_CONSTRAINT : OBJECT_CONSTRAINT, 0);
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
    skip_balanced(p, "{", "}");
}

GenericStruct *parser_find_generic_struct(Token name) {
    for (GenericStruct *generic = generic_structs; generic; generic = generic->next)
        if (token_module(generic->name) == token_module(name) &&
            equal(generic->name.text, name.text))
            return generic;
    return NULL;
}

int generic_struct_export(Token name) {
    GenericStruct *generic = parser_find_generic_struct(name);
    return generic ? generic->exported : -1;
}

int generic_callable_export(Token name) {
    GenericStruct *generic = parser_find_generic_struct(name);
    return generic && generic->callable ? generic->exported : -1;
}

/* Validate ownership on the template itself. Specialized bodies still go
   through the normal struct parser and full field and layout checks. */
static void scan_generic_struct_body(Parser *p, TypeParameter *outer) {
    require(p, "{");
    while (!take(p, "}")) {
        if (take(p, "constructor")) {
            skip_balanced(p, "(", ")");
            skip_balanced(p, "{", "}");
        } else if (parser_starts_generic(p)) {
            take(p, "weak");
            parser_skip_type(p);
            parser_name(p, 0);
            TypeParameter *parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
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
            Token type = p->token;
            if (!parser_skip_type(p))
                fail("expected a generic struct field type");
            Token field = parser_name(p, 0);
            Type primitive = type_of(type.text);
            if (!parser_has_prefix(field.text, 'v') || primitive == VOID ||
                equal(type.text, "List") || equal(type.text, "Map") || equal(type.text, "Set")) {
                locate(field);
                fail("struct field '%s' requires a primitive, string, supported nullable, or struct value",
                     field.text);
            }
            require(p, ";");
        }
    }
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
        generic->parameters = parse_type_parameters(p, UNMANAGED_CONSTRAINT, 0);
        generic->body = *p;
        generic->next = generic_structs;
        generic_structs = generic;
        scan_generic_struct_body(p, generic->parameters);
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
    generic->parameters = parse_type_parameters(p, VALUE_CONSTRAINT, 1);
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
    TypeArgument *placeholders = NULL;
    TypeArgument **placeholder_tail = &placeholders;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        TypeArgument *argument = allocate(sizeof(*argument));
        argument->type = parameter->object_constraint ? OBJECT : INTEGER;
        *placeholder_tail = argument;
        placeholder_tail = &argument->next;
    }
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

static int same_type_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right && left->type == right->type && left->class_type == right->class_type) {
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

static int same_struct_specialization_arguments(TypeArgument *left, TypeArgument *right) {
    while (left && right) {
        if (left->type && right->type) {
            if (left->type != right->type || left->class_type != right->class_type)
                return 0;
        } else if (left->unresolved_name.text && right->unresolved_name.text) {
            if (!same_collection_referent(left->unresolved_name, right->unresolved_name))
                return 0;
        } else {
            TypeArgument *unresolved = left->type ? right : left;
            TypeArgument *resolved = left->type ? left : right;
            if (!unresolved->unresolved_name.text)
                return 0;
            if (resolved->type == OBJECT) {
                if (!resolved->class_type)
                    return 0;
                Token name = resolved->class_type->name;
                TypeArgument *arguments = NULL;
                GenericTypeUse instance = {0};
                if (generic_type_parts(OBJECT, resolved->class_type, &name, &arguments)) {
                    instance.arguments = arguments;
                    name.generic_type = &instance;
                }
                if (!same_collection_referent(unresolved->unresolved_name, name))
                    return 0;
            } else {
                StructType *structure = find_struct(unresolved->unresolved_name);
                if (!structure || structure->type != resolved->type)
                    return 0;
            }
        }
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

/* Reserve the value type while parsing, before its template or imported
   module is necessarily available. All spellings of the same tuple reuse it. */
StructType *intern_generic_struct(GenericTypeUse *use) {
    enum { MAX_STRUCT_SPECIALIZATIONS = 1024 };
    if (use->structure)
        return use->structure;
    Token name = use->name;
    GenericStruct *generic = parser_find_generic_struct(name);
    TypeParameter *parameter = generic ? generic->parameters : NULL;
    for (TypeArgument *argument = use->arguments; argument; argument = argument->next) {
        if (argument->unresolved_name.text && !argument->type &&
            generic && (!generic->callable || (parameter && !parameter->object_constraint)))
            argument->type = intern_struct(argument->unresolved_name)->type;
        if (parameter)
            parameter = parameter->next;
    }
    for (StructSpecialization *entry = struct_specializations; entry; entry = entry->next)
        if (token_module(entry->name) == token_module(name) && equal(entry->name.text, name.text) &&
            same_struct_specialization_arguments(entry->arguments, use->arguments))
            return use->structure = entry->structure;

    if (struct_specialization_count == MAX_STRUCT_SPECIALIZATIONS) {
        locate(name);
        fail("generic struct specialization limit exceeded");
    }
    size_t length = strlen(name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", name.text, ++struct_specialization_count);
    Token synthetic = name;
    synthetic.text = symbol;
    synthetic.qualified = token_module(name);
    StructType *structure = intern_struct(synthetic);
    structure->external_use = (Token){0};
    StructSpecialization *entry = allocate(sizeof(*entry));
    *entry = (StructSpecialization){name, use->arguments, structure, struct_specializations};
    struct_specializations = entry;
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
    parser_validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 1);
    if (structure->defined)
        return structure;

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
    return structure;
}

Class *resolve_generic_class(GenericTypeUse *use) {
    enum { MAX_CLASS_SPECIALIZATIONS = 1024 };
    if (use->type)
        return use->type;
    Token name = use->name;
    locate(name);
    GenericClass *generic = parser_find_generic_class(name);
    if (!generic)
        fail("unknown generic class '%s'", name.text);
    require_visible(name, generic->exported);
    parser_validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 0);
    for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_type_arguments(entry->arguments, use->arguments))
            return use->type = entry->type;
    if (class_specialization_count == MAX_CLASS_SPECIALIZATIONS)
        fail("generic class specialization limit exceeded");

    Class *class_type = allocate(sizeof(*class_type));
    ClassSpecialization *entry = allocate(sizeof(*entry));
    *entry = (ClassSpecialization){use->arguments, class_type, generic->specializations};
    generic->specializations = entry;
    class_type->name = generic->name;
    size_t length = strlen(generic->name.text) + 16;
    char *symbol = allocate(length);
    snprintf(symbol, length, "%s#%u", generic->name.text, ++class_specialization_count);
    class_type->name.text = symbol;
    class_type->generic_instance = 1;
    class_type->interface_type = generic->interface_type;
    class_type->abstract_class = generic->abstract_class;
    class_type->exported = generic->exported;
    Class **tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = use->type = class_type;

    parser_validate_type_arguments(name, generic->parameters, use->arguments, generic->parameters, use->arguments, 1);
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
    return class_type;
}

static Function *specialize_generic(Expression *call, TypeArgument *arguments, GenericFunction *generic) {
    enum { MAX_SPECIALIZATIONS = 1024 };
    locate(call->token);
    if (!generic)
        fail("unknown generic function '%s'", call->token.text);
    if (!generic->signature.function.generic_template)
        require_visible(call->token, generic->exported);
    parser_validate_type_arguments(call->token, generic->parameters, arguments, NULL, NULL, 0);
    parser_validate_type_arguments(call->token, generic->parameters, arguments,
                            parser_combined_type_parameters(generic->parameters, generic->outer_parameters),
                            parser_combined_type_arguments(arguments, generic->outer_arguments), 1);
    for (Specialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_type_arguments(entry->arguments, arguments))
            return call->specialization = entry->function;
    if (specialization_count == MAX_SPECIALIZATIONS)
        fail("generic specialization limit exceeded");
    Specialization *entry = allocate(sizeof(*entry));
    entry->arguments = arguments;
    entry->next = generic->specializations;
    generic->specializations = entry;
    Function *function = allocate(sizeof(*function));
    entry->function = call->specialization = function;
    function->name = generic->name;
    function->exported = generic->exported;
    function->owner = generic->signature.function.owner;
    function->struct_owner = generic->signature.function.struct_owner;
    function->static_method = generic->signature.function.static_method;
    function->protected_member = generic->signature.function.protected_member;
    function->mutates_receiver = generic->signature.function.mutates_receiver;
    function->generic_origin = &generic->signature.function;
    function->generic_arguments = arguments;
    function->abstract_method = generic->signature.function.abstract_method;
    if (function->abstract_method)
        function->virtual_root = function;
    function->specialization_id = ++specialization_count;
    Function **tail = &functions;
    while (*tail)
        tail = &(*tail)->next;
    *tail = function;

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
    for (Binding *binding = function->parameters; binding; binding = binding->next) {
        if (function->owner || function->struct_owner || binding->list_type) {
            if (binding->type == WEAK && !binding->class_type && binding->class_name.text)
                binding->class_type = reference_class(binding->class_name, binding->list_type);
        }
        if ((binding->type == WEAK && !binding->class_type &&
             !binding->list_type) ||
            binding->type == EMBEDDED) {
            locate(function->name);
            fail("generic function parameter '%s' must be a value", binding->name);
        }
        if (binding->type == VOID) {
            locate(function->name);
            fail("parameter '%s' cannot have type void", binding->name);
        }
    }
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
    for (GenericFunction *generic = generics; generic; generic = generic->next)
        if (&generic->signature.function == method && method->generic_template)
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
            Expression *call = *next_generic_call;
            next_generic_call = &call->next_generic_call;
            if (parser_find_generic_struct(call->token))
                call->token = register_generic_type(call->token, call->type_arguments);
            else
                specialize_call(call, call->type_arguments);
        }
    }
}

