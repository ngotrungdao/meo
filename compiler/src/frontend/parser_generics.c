#include "parser_generic_internal.h"
#include <stdio.h>
#include <string.h>

int generic_method_named(const char *name) {
    for (GenericFunction *generic = meo_context->generics; generic; generic = generic->next)
        if (generic->signature.function.generic_template && equal(generic->name.text, name))
            return 1;
    return 0;
}

static TypeParameter *parse_type_parameters(Parser *p, int iterable);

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
    Token name = parser_symbol(p);
    require_visible(name, exported);
    StructType *callable = find_struct(name);
    if ((callable && callable->defined) || find_class(name) || find_function(name) ||
        parser_find_generic_class(name) || parser_find_generic_alias(name) ||
        generic_function_export(name) >= 0)
        fail("duplicate type or function '%s'", name.text);
    if (equal(p->token.text, "<")) {
        GenericAlias *generic = allocate(sizeof(*generic));
        generic->name = name;
        generic->exported = exported;
        generic->parameters = parse_type_parameters(p, 0);
        require(p, "=");
        generic->body = *p;
        generic->next = meo_context->generic_aliases;
        meo_context->generic_aliases = generic;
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
    if (equal(p->token.text, "own") || equal(p->token.text, "embed")) {
        if (parser_role(&probe)) return 0;
    }
    take(&probe, "weak");
    int result = parser_skip_type(&probe) && probe.token.kind == NAME;
    if (result)
        advance(&probe);
    locate(p->token);
    return result && equal(probe.token.text, "<");
}

/* Generic bodies may never be instantiated. Follow file qualifiers while
   consuming their tokens, without treating member names or prose as uses. */
static void skip_contents(Parser *p, GenericClass *owner);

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
            skip_contents(&embedded, NULL);
            cursor = embedded.rest;
        } else {
            cursor++;
        }
    }
    locate(token);
}

static void skip_contents(Parser *p, GenericClass *owner) {
    int after_dot = 0, member_start = 1;
    unsigned depth = 1;
    while (depth) {
        Token token = p->token;
        if (token.kind == END)
            fail("expected '}' in generic function");
        parser_check_disabled_collection(p);
        if (equal(token.text, "{")) depth++;
        if (equal(token.text, "}") && !--depth) return;
        if (owner && depth == 1) {
            if (member_start && token.kind == NAME)
                parser_deferred_field(p, owner);
            member_start = equal(token.text, ";") || equal(token.text, "}");
        }
        if (meo_context->semantic_observer && token.kind == TEMPLATE)
            observe_template(p);
        int candidate = !after_dot && token.kind == NAME;
        after_dot = equal(token.text, ".") || equal(token.text, "?.");
        advance(p);
        if (candidate && equal(p->token.text, "."))
            resolve_import_qualifier(p->unit, token);
    }
}

static void skip_body(Parser *p, GenericClass *owner) {
    require(p, "{");
    skip_contents(p, owner);
    advance(p);
}

static TypeParameter *parse_type_parameters(Parser *p, int iterable) {
    require(p, "<");
    TypeParameter *parameters = NULL;
    TypeParameter **tail = &parameters;
    do {
        Token name = parser_symbol(p);
        for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
            if (equal(parameter->name.text, name.text)) {
                locate(name);
                fail("duplicate type parameter '%s'", name.text);
            }
        require(p, ":");
        *tail = allocate(sizeof(**tail));
        (*tail)->name = name;
        TypeConstraint **constraint_tail = &(*tail)->constraints;
        do {
            TypeConstraint *constraint = allocate(sizeof(*constraint));
            constraint->bound = *p;
            if (iterable && take(p, "iterable")) {
                if ((*tail)->item_names[0].text)
                    fail("duplicate iterable constraint");
                require(p, "<");
                (*tail)->item_names[0] = parser_symbol(p);
                if (take(p, ","))
                    (*tail)->item_names[1] = parser_symbol(p);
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
                                int abstract_class, int noncopyable) {
    if (parser_find_generic_class(name) || find_class(name))
        fail("duplicate %s '%s'", interface_type ? "interface" : "class", name.text);
    GenericClass *generic = allocate(sizeof(*generic));
    generic->name = name;
    generic->exported = exported;
    generic->interface_type = interface_type;
    generic->abstract_class = abstract_class;
    generic->noncopyable = noncopyable;
    generic->parameters = parse_type_parameters(p, 0);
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
    skip_body(p, interface_type ? NULL : generic);
}

GenericAlias *parser_find_generic_alias(Token name) {
    for (GenericAlias *generic = meo_context->generic_aliases; generic; generic = generic->next)
        if (same_declaration_name(generic->name, name))
            return generic;
    return NULL;
}

int generic_alias_export(Token name) {
    GenericAlias *generic = parser_find_generic_alias(name);
    return generic ? generic->exported : -1;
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

void validate_generic_alias_names(void) {
    for (GenericAlias *generic = meo_context->generic_aliases; generic; generic = generic->next) {
        Token name = generic->name;
        if (find_class(name) || parser_find_generic_class(name) || find_function(name) ||
            parser_find_generic_function(name)) {
            locate(name);
            fail("generic alias '%s' conflicts with another declaration", name.text);
        }
    }
}

/* A template can remain unused. Resolve its concrete field names once all
   imports are valid. Both lists are prepended, so retain the first source
   occurrence by scanning to the end. */
void validate_deferred_class_fields(void) {
    Token first = {0};
    for (GenericClass *owner = meo_context->generic_classes; owner; owner = owner->next) {
        for (DeferredFieldType *field = owner->field_types; field; field = field->next) {
            StructType *type = find_struct(field->name);
            if (type && type->boundary_record)
                first = field->name;
        }
    }
    if (first.text) {
        require_visible(first, find_struct(first)->exported);
        require_class_field_storage(find_struct(first)->type, LIST_NONE, first);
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

Function *parser_generic(Parser *p, int exported, Class *owner,
                               int static_method, int abstract_method) {
    GenericFunction *generic = allocate(sizeof(*generic));
    generic->outer_parameters = p->type_parameters;
    generic->outer_arguments = p->type_arguments;
    unsigned previous_inference_count = p->generic_inference_count;
    int previous_signature_probe = p->generic_signature_probe;
    generic->result = *p;
    take(p, "weak");
    parser_deferred_type(p);
    generic->name = parser_symbol(p);
    if (!owner)
        require_visible(generic->name, exported);
    if (!owner && equal(generic->name.text, "main"))
        fail("reserved generic function name '%s'", generic->name.text);
    if (!owner && parser_find_generic_function(generic->name))
        fail("duplicate generic function '%s'", generic->name.text);
    generic->exported = exported;
    generic->next = meo_context->generics;
    meo_context->generics = generic;
    generic->parameters = parse_type_parameters(p, 1);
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
    signature->function.static_method = static_method;
    signature->function.generic_template = owner != NULL;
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
    else
        skip_body(p, NULL);
    p->type_parameters = generic->outer_parameters;
    p->type_arguments = generic->outer_arguments;
    p->generic_signature_probe = previous_signature_probe;
    p->generic_inference_count = previous_inference_count;
    return &signature->function;
}
