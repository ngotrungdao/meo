#include "parser_generic_internal.h"
#include <stdio.h>
#include <string.h>

int generic_method_named(const char *name) {
    for (GenericFunction *generic = meo_context->generics; generic; generic = generic->next)
        if (generic->signature.function.generic_template && equal(generic->name.text, name))
            return 1;
    return 0;
}

static TypeParameter *parse_type_parameters(Parser *p, Constraint required, int iterable);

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
    name.range = p->token.range;
    advance(p);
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
    if (!p->generic_signature_probe)
        queue_generic_call(call);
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
        generic->next = meo_context->generic_structs;
        meo_context->generic_structs = generic;
        take(p, "weak");
        if (!parser_deferred_type(p))
            fail("expected callable result type");
        require(p, "Function");
        require(p, "(");
        if (!take(p, ")")) {
            do {
                take(p, "weak");
                if (!parser_deferred_type(p))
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

GenericFunction *parser_find_generic_function(Token name) {
    for (GenericFunction *generic = meo_context->generics; generic; generic = generic->next)
        if (!generic->signature.function.generic_template &&
            same_declaration_name(generic->name, name))
            return generic;
    return NULL;
}

GenericSignature *generic_signature(Token name) {
    GenericFunction *generic = parser_find_generic_function(name);
    return generic ? &generic->signature : NULL;
}

int generic_function_export(Token name) {
    GenericFunction *generic = parser_find_generic_function(name);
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

/* Generic bodies may never be instantiated. Follow file qualifiers while
   consuming their tokens, without treating member names or prose as uses. */
static void skip_contents(Parser *p, const char *open, const char *close);

static void observe_template(Parser *p) {
    Token token = p->token;
    const char *cursor = token.text + 1;
    while (*cursor) {
        if (*cursor == '\\' && cursor[1]) {
            cursor += 2;
        } else if (cursor[0] == '$' && cursor[1] == '{') {
            Parser embedded = *p;
            if (++embedded.interpolation_depth > 256)
                fail("interpolation nesting limit exceeded");
            embedded.rest = cursor + 2;
            embedded.base = token.text;
            embedded.base_offset = token.range.begin;
            embedded.file = token.range.file;
            embedded.line = token.line;
            advance(&embedded);
            skip_contents(&embedded, "{", "}");
            cursor = embedded.rest;
        } else {
            cursor++;
        }
    }
    locate(token);
}

static void skip_contents(Parser *p, const char *open, const char *close) {
    int after_dot = 0;
    unsigned depth = 1;
    while (depth) {
        Token token = p->token;
        if (token.kind == END)
            fail("expected '%s' in generic function", close);
        parser_check_disabled_collection(p);
        if (equal(token.text, open)) depth++;
        if (equal(token.text, close) && !--depth) return;
        if (meo_context->semantic_observer && token.kind == TEMPLATE)
            observe_template(p);
        int candidate = !after_dot && token.kind == NAME;
        after_dot = equal(token.text, ".") || equal(token.text, "?.");
        advance(p);
        if (candidate && equal(p->token.text, "."))
            resolve_import_qualifier(p->unit, token);
    }
}

static void skip_balanced(Parser *p, const char *open, const char *close) {
    require(p, open);
    skip_contents(p, open, close);
    advance(p);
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
                if ((*tail)->item_names[0].text)
                    fail("duplicate iterable constraint");
                require(p, "<");
                (*tail)->item_names[0] = parser_name(p, 0);
                if (take(p, ","))
                    (*tail)->item_names[1] = parser_name(p, 0);
                require(p, ">");
                constraint->constraint = OBJECT_CONSTRAINT;
            } else {
                constraint->constraint = take_builtin_constraint(p);
            }
            if (!constraint->constraint) {
                if (!parser_deferred_type(p))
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
        for (unsigned n = 0; n < 2 && source->item_names[n].text; ++n) {
            unsigned index = 0;
            for (TypeParameter *item = parameters; item; item = item->next) {
                ++index;
                if (!item->item_names[0].text && equal(item->name.text, source->item_names[n].text))
                    source->iterable_items[n] = index;
            }
            if (!source->iterable_items[n])
                fail("iterable requires a separate element type parameter");
        }
    }
    parser_register_bounds(parameters, p->type_parameters);
    return parameters;
}

GenericClass *parser_find_generic_class(Token name) {
    for (GenericClass *generic = meo_context->generic_classes; generic; generic = generic->next)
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
    generic->next = meo_context->generic_classes;
    meo_context->generic_classes = generic;
    if (!interface_type && take(p, "extends") && !parser_deferred_type(p))
        fail("expected a base class type");
    if (!interface_type && take(p, "implements")) {
        do {
            if (!parser_deferred_type(p))
                fail("expected an interface type");
        } while (take(p, ","));
    }
    if (take(p, "iterates") && !parser_deferred_type(p))
        fail("expected an iterator class");
    take(p, "indexed");
    skip_balanced(p, "{", "}");
}

GenericStruct *parser_find_generic_struct(Token name) {
    for (GenericStruct *generic = meo_context->generic_structs; generic; generic = generic->next)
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
            parser_deferred_type(p);
            parser_name(p, 0);
            TypeParameter *parameters = parse_type_parameters(p, ANY_CONSTRAINT, 1);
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
            parser_deferred_type(p);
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
            parameter->declaration = field;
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
        generic->next = meo_context->generic_structs;
        meo_context->generic_structs = generic;
        scan_generic_struct_body(p, generic);
        return;
    }
    structure = intern_struct(name);
    structure->exported = exported;
    structure->name = name;
    parser_struct_body(p, structure);
}

void validate_generic_struct_names(void) {
    for (GenericStruct *generic = meo_context->generic_structs; generic; generic = generic->next) {
        Token name = generic->name;
        if (find_class(name) || parser_find_generic_class(name) || find_function(name) ||
            parser_find_generic_function(name)) {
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
                               int static_method, int abstract_method) {
    GenericFunction *generic = allocate(sizeof(*generic));
    generic->outer_parameters = p->type_parameters;
    generic->outer_arguments = p->type_arguments;
    unsigned previous_inference_count = p->generic_inference_count;
    int previous_signature_probe = p->generic_signature_probe;
    generic->result = *p;
    take(p, "weak");
    parser_deferred_type(p);
    generic->name = parser_name(p, 0);
    if (!owner && !structure)
        require_visible(generic->name, exported);
    if (!owner && !structure && equal(generic->name.text, "main"))
        fail("reserved generic function name '%s'", generic->name.text);
    if (!owner && !structure && parser_find_generic_function(generic->name))
        fail("duplicate generic function '%s'", generic->name.text);
    generic->exported = exported;
    generic->next = meo_context->generics;
    meo_context->generics = generic;
    generic->parameters = parse_type_parameters(p, ANY_CONSTRAINT, 1);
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
    signature->function.generic_template = owner || structure;
    signature->function.abstract_method = abstract_method;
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
        if (!source->iterable_items[0]) continue;
        int used = 0;
        for (Binding *b = signature->function.parameters; b; b = b->next) {
            if (b->type_parameter != index || b->type != WEAK) continue;
            for (unsigned n = 0; n < 2; ++n)
                b->iterable_items[n] = source->iterable_items[n];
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
