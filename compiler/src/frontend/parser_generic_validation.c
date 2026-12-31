#include "parser_generic_internal.h"
#include "../types/argument_slots.h"

void parser_require_type_arity(Token use, unsigned arguments, unsigned parameters) {
    if (!meo_type_arity_matches(arguments, parameters)) {
        locate(use);
        fail("wrong number of type arguments to '%s'", use.text);
    }
}

void parser_require_nonnullable_bound(Token use, int nullable) {
    if (nullable) {
        locate(use);
        fail("a class or interface constraint cannot be nullable");
    }
}

typedef struct PendingConstraint {
    Token use, bound;
    Class *actual;
    struct PendingConstraint *next;
} PendingConstraint;

typedef struct PendingIteration {
    Token use;
    TypeArgument *source, *items[2];
    struct PendingIteration *next;
} PendingIteration;

typedef struct BoundDeclaration {
    TypeParameter *parameters, *outer;
    struct BoundDeclaration *next;
} BoundDeclaration;

void parser_register_bounds(TypeParameter *parameters, TypeParameter *outer) {
    for (TypeParameter *p = parameters; p; p = p->next)
        for (TypeConstraint *entry = p->constraints; entry; entry = entry->next)
            if (entry->named_bound) {
                BoundDeclaration *group = allocate(sizeof(*group));
                *group = (BoundDeclaration){parameters, outer, meo_context->bound_declarations};
                meo_context->bound_declarations = group;
                return;
            }
}

static void reject_argument(Token use, TypeParameter *parameter, TypeArgument *argument, Constraint kind) {
    locate(use);
    const char *actual = argument->class_type ? argument->class_type->name.text :
        argument->unresolved_name.text ? argument->unresolved_name.text :
        argument->type ? type_name(argument->type) : "unresolved";
    if (use.text && parameter->name.line)
        fail("type argument for '%s' must be %s; got %s at '%s' (constraint %s declared on line %d)",
             parameter->name.text, builtin_constraint(kind)->requirement, actual, use.text,
             builtin_constraint(kind)->name, parameter->name.line);
    fail("type argument for '%s' must be %s", parameter->name.text, builtin_constraint(kind)->requirement);
}

/* Early explicit uses and late inferred uses must agree once layout is known. */
static int satisfies_layout_bound(Type type, StructType *structure, Constraint kind) {
    if (kind == HASHABLE_CONSTRAINT)
        return map_key_supported(type);
    Type base = base_value_type(type);
    return structure ? !structure->managed : (base >= INTEGER && base <= BOOL) || base == CHAR4;
}

static void check_pending_bound(StructType *structure, Token use, Constraint kind) {
    if (use.text && !satisfies_layout_bound(structure->type, structure, kind)) {
        locate(use);
        fail("generic type argument '%s' must be %s", structure->name.text,
             builtin_constraint(kind)->requirement);
    }
}

void validate_generic_layout(StructType *structure) {
    if (structure->generic_value_use.text)
        validate_generic_value_storage(structure, structure->generic_value_use);
    if (structure->message_use.text)
        validate_message_argument(structure->type, structure->message_use);
    check_pending_bound(structure, structure->unmanaged_use, UNMANAGED_CONSTRAINT);
    check_pending_bound(structure, structure->hashable_use, HASHABLE_CONSTRAINT);
}

/* Resolve a tuple slot once, regardless of how many bounds the parameter has.
   Named subtype relationships are checked after the complete tuple exists. */
static void validate_type_argument(Token use, TypeParameter *parameter, TypeArgument *argument) {
    Token name = argument->unresolved_name;
    if (argument->list_type) {
        check_generic_reference(use, RT_NONE, argument->class_type, argument->list_type, parameter->iterable_items[0]);
        if (name.text)
            argument->class_type = reference_class(name, argument->list_type);
        return;
    }
    if (parameter->capabilities & OBJECT_CONSTRAINT) {
        if (name.text) {
            argument->class_type = require_class(name);
            argument->type = OBJECT;
        }
        check_generic_reference(use, RT_NONE, argument->class_type, LIST_NONE, parameter->iterable_items[0]);
        if (argument->type != OBJECT || !argument->class_type)
            reject_argument(use, parameter, argument, OBJECT_CONSTRAINT);
        return;
    }

    Constraint first = parameter->constraints->constraint;
    if (argument->type == OBJECT)
        reject_argument(use, parameter, argument, first);
    if (name.text) {
        if (name.generic_type ? generic_class_export(name) >= 0 : find_class(name) != NULL) {
            if (first == VALUE_CONSTRAINT && !name.generic_type)
                fail("generic type argument '%s' must be a defined value type", name.text);
            reject_argument(use, parameter, argument, first);
        }
        StructType *value = name.generic_type ? resolve_generic_alias(name.generic_type) : intern_struct(name);
        if (name.qualified && value->defined)
            require_visible(name, value->exported);
        argument->type = value->type;
    }
    Type type = argument->type;
    if (!value_type_candidate(type))
        reject_argument(use, parameter, argument, first);
    StructType *structure = struct_for_type(base_value_type(type));
    if (structure) {
        locate(use);
        if (structure->native_opaque)
            fail("opaque C struct '%s' cannot be used as a generic value argument", structure->name.text);
        if (structure->exception_type)
            fail("exception type '%s' cannot be used as a generic argument", structure->name.text);
        validate_generic_value_storage(structure, use);
    }

    /* Layout-dependent facts are deferred for forward declarations. A
       numeric argument already proves its implied storage and message rules. */
    unsigned facts = is_integer_type(type) ? INTEGER_CONSTRAINT :
                     is_float_type(type) ? NUMERIC_CONSTRAINT : 0;
    facts = implied_constraints(facts);
    for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next) {
        Constraint kind = entry->constraint;
        if (facts & kind)
            continue;
        if (kind == NUMERIC_CONSTRAINT || kind == INTEGER_CONSTRAINT)
            reject_argument(use, parameter, argument, kind);
        if (structure && !structure->defined && kind != UNMANAGED_CONSTRAINT && kind != HASHABLE_CONSTRAINT)
            fail("generic type argument '%s' must be a defined value type", structure->name.text);
        if (kind == MESSAGE_CONSTRAINT)
            validate_message_argument(type, use);
        if (kind == UNMANAGED_CONSTRAINT || kind == HASHABLE_CONSTRAINT) {
            if (structure && !structure->ordered) {
                Token *pending = kind == UNMANAGED_CONSTRAINT ?
                                 &structure->unmanaged_use : &structure->hashable_use;
                if (!pending->text)
                    *pending = use;
            } else if (!satisfies_layout_bound(type, structure, kind))
                reject_argument(use, parameter, argument, kind);
        }
        facts |= kind;
    }
}

void parser_validate_type_arguments(Token use, TypeParameter *parameter, TypeArgument *argument) {
    for (; argument && parameter; argument = argument->next, parameter = parameter->next)
        validate_type_argument(use, parameter, argument);
    unsigned arguments = 0, parameters = 0;
    for (; argument; argument = argument->next) ++arguments;
    for (; parameter; parameter = parameter->next) ++parameters;
    parser_require_type_arity(use, arguments, parameters);
}

/* Named bounds can depend on later parameters or the enclosing type.
   Resolve the whole tuple first. Recursive classes must also be published. */
void parser_check_named_bounds(Token use, TypeParameter *parameters, TypeArgument *arguments,
                               TypeParameter *outer, TypeArgument *outer_arguments) {
    TypeParameter *scope = parameters;
    TypeArgument *scope_arguments = arguments;
    if (outer) {
        scope = parser_combined_type_parameters(parameters, outer);
        scope_arguments = parser_combined_type_arguments(arguments, outer_arguments);
    }
    TypeArgument *argument = arguments;
    for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next, argument = argument->next) {
        if (parameter->iterable_items[0]) {
            PendingIteration *pending = allocate(sizeof(*pending));
            *pending = (PendingIteration){.use = use, .source = argument, .next = meo_context->pending_iterations};
            for (unsigned n = 0; n < 2 && parameter->iterable_items[n]; ++n) {
                TypeArgument *item = arguments;
                for (unsigned i = 1; i < parameter->iterable_items[n]; ++i) item = item->next;
                pending->items[n] = item;
            }
            meo_context->pending_iterations = pending;
        }
        for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next) {
            if (!entry->named_bound)
                continue;
            if (argument->list_type) {
                locate(use);
                fail("a built-in collection cannot satisfy a named bound");
            }
            Parser bound = entry->bound;
            bound.type_parameters = scope;
            bound.type_arguments = scope_arguments;
            bound.generic_signature_probe = 0;
            Token name = parser_named_type(&bound);
            name = parser_generic_suffix(&bound, name);
            parser_require_nonnullable_bound(bound.token, equal(bound.token.text, "?"));
            /* Generic bounds are already on the type work list. Resolving
               here would recursively parse another class for each bound. */
            PendingConstraint *pending = allocate(sizeof(*pending));
            *pending = (PendingConstraint){use, name, argument->class_type, meo_context->pending_constraints};
            meo_context->pending_constraints = pending;
        }
    }
}

void check_named_constraint(Token use, Token bound, Class *actual, Class *required) {
    if (reference_assignable(actual, required))
        return;
    locate(use);
    fail("type argument '%s' must %s '%s'", actual->name.text,
         required->interface_type ? "implement" : "extend", bound.text);
}

void validate_generic_constraints(void) {
    while (meo_context->bound_declarations) {
        BoundDeclaration *group = meo_context->bound_declarations;
        meo_context->bound_declarations = group->next;
        validate_bound_patterns(group->parameters, group->outer);
    }
    while (meo_context->pending_iterations) {
        PendingIteration *pending = meo_context->pending_iterations;
        meo_context->pending_iterations = pending->next;
        locate(pending->use);
        TypeArgument *source = pending->source;
        CollectionShape shape = iterable_shape(source->list_type, source->class_type, pending->items[1] ? 2 : 1);
        for (unsigned i = 0; i < shape.count; ++i) {
            CollectionMember actual = shape.members[i];
            if (!argument_matches(pending->items[i], actual.type == WEAK ? OBJECT : actual.type,
                                  actual.referent, LIST_NONE))
                fail("iterable element type does not match source");
        }
    }
    while (meo_context->pending_constraints) {
        PendingConstraint *pending = meo_context->pending_constraints;
        meo_context->pending_constraints = pending->next;
        check_named_constraint(pending->use, pending->bound, pending->actual, require_class(pending->bound));
    }
}

