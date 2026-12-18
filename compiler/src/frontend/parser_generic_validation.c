#include "parser_generic_internal.h"

typedef struct PendingConstraint {
    Token use, bound;
    Class *actual, *required;
    struct PendingConstraint *next;
} PendingConstraint;

static PendingConstraint *pending_constraints;
static TypeConstraint *bound_declarations;

void parser_reset_generic_constraints(void) {
    pending_constraints = NULL;
    bound_declarations = NULL;
}

void parser_register_bound_declaration(TypeConstraint *constraint) {
    constraint->next_bound = bound_declarations;
    bound_declarations = constraint;
}

static void validate_type_argument(Token use, TypeParameter *parameter, TypeConstraint *entry,
                                   TypeArgument *argument, TypeParameter *scope,
                                   TypeArgument *scope_arguments, int check_bounds) {
    if (entry->constraint == OBJECT_CONSTRAINT) {
        if (argument->unresolved_name.text) {
            argument->class_type = require_class(argument->unresolved_name);
            argument->type = OBJECT;
        }
        if (argument->type != OBJECT || !argument->class_type || argument->class_type->interface_type) {
            locate(use);
            fail("type argument for '%s' must be a class", parameter->name.text);
        }
        if (check_bounds && entry->named_bound) {
            Parser bound = entry->bound;
            bound.type_parameters = scope;
            bound.type_arguments = scope_arguments;
            bound.generic_signature_probe = 0;
            Token name = parser_named_type(&bound);
            name = parser_generic_suffix(&bound, name);
            if (equal(bound.token.text, "?")) {
                locate(bound.token);
                fail("a class or interface constraint cannot be nullable");
            }
            Class *required = require_class(name);
            PendingConstraint *pending = allocate(sizeof(*pending));
            *pending = (PendingConstraint){use, name, argument->class_type, required, pending_constraints};
            pending_constraints = pending;
        }
    } else if (entry->constraint == NUMERIC_CONSTRAINT || entry->constraint == INTEGER_CONSTRAINT) {
        Type type = argument->type;
        if (!is_integer_type(type) &&
            (entry->constraint == INTEGER_CONSTRAINT || (type != FLOAT && type != FLOAT32))) {
            locate(use);
            fail("type argument for '%s' must be %s", parameter->name.text,
                 entry->constraint == INTEGER_CONSTRAINT ? "an integer type" : "a numeric type");
        }
    } else {
        const char *constraint = entry->constraint == UNMANAGED_CONSTRAINT ? "an unmanaged value" :
                                 entry->constraint == HASHABLE_CONSTRAINT ? "a hashable type" : "a value type";
        Token unresolved = argument->unresolved_name;
        int managed = unresolved.generic_type ? generic_class_export(unresolved) >= 0 :
                      unresolved.text && find_class(unresolved);
        if (argument->type == OBJECT ||
            (managed && (entry->constraint == UNMANAGED_CONSTRAINT ||
                         entry->constraint == HASHABLE_CONSTRAINT)) ||
            (unresolved.generic_type && managed)) {
            locate(use);
            fail("type argument for '%s' must be %s", parameter->name.text, constraint);
        }
        if (unresolved.text) {
            StructType *structure = unresolved.generic_type ? resolve_generic_struct(unresolved.generic_type) :
                                   intern_struct(unresolved);
            if (unresolved.qualified && structure->defined)
                require_visible(unresolved, structure->exported);
            argument->type = structure->type;
        }
        StructType *structure = struct_for_type(base_value_type(argument->type));
        if (structure && structure->native_opaque) {
            locate(use);
            fail("opaque C struct '%s' cannot be used as a generic value argument", structure->name.text);
        }
        if (structure && structure->exception_type) {
            locate(use);
            fail("exception type '%s' cannot be used as a generic argument", structure->name.text);
        }
        if (structure && !structure->defined && entry->constraint != UNMANAGED_CONSTRAINT &&
            entry->constraint != HASHABLE_CONSTRAINT)
            fail("generic type argument '%s' must be a defined value type", structure->name.text);
        if (entry->constraint == UNMANAGED_CONSTRAINT) {
            Type base = base_value_type(argument->type);
            if (structure)
                structure->unmanaged_use = use;
            if ((structure && structure->managed) ||
                ((base < INTEGER || (base > BOOL && base != CHAR4)) && !structure)) {
                locate(use);
                fail("type argument for '%s' must be an unmanaged value", parameter->name.text);
            }
        }
        if (entry->constraint == HASHABLE_CONSTRAINT) {
            if (structure && !structure->ordered)
                structure->hashable_use = use;
            else if (!map_key_supported(argument->type)) {
                locate(use);
                fail("type argument for '%s' must be a hashable type", parameter->name.text);
            }
        }
    }
}

void parser_validate_type_arguments(Token use, TypeParameter *parameter, TypeArgument *arguments,
                                    TypeParameter *scope, TypeArgument *scope_arguments, int check_bounds) {
    TypeArgument *argument = arguments;
    for (; argument && parameter; argument = argument->next, parameter = parameter->next)
        for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
            validate_type_argument(use, parameter, entry, argument, scope, scope_arguments, check_bounds);
    if (argument || parameter) {
        locate(use);
        fail("wrong number of type arguments to '%s'", use.text);
    }
}

void validate_generic_constraints(void) {
    while (bound_declarations) {
        TypeConstraint *constraint = bound_declarations;
        bound_declarations = constraint->next_bound;
        Parser bound = constraint->bound;
        bound.type_parameters = NULL;
        bound.type_arguments = NULL;
        Token name = parser_named_type(&bound);
        if (equal(bound.token.text, "<")) {
            GenericClass *generic = parser_find_generic_class(name);
            if (!generic) {
                locate(name);
                fail("unknown generic class or interface '%s'", name.text);
            }
            require_visible(name, generic->exported);
            advance(&bound);
            if (!parser_skip_type_list(&bound))
                fail("expected generic constraint type arguments");
        } else {
            require_class(name);
        }
        if (equal(bound.token.text, "?")) {
            locate(bound.token);
            fail("a class or interface constraint cannot be nullable");
        }
    }
    while (pending_constraints) {
        PendingConstraint *pending = pending_constraints;
        pending_constraints = pending->next;
        if (!(pending->required->interface_type ?
              implements_interface(pending->actual, pending->required) :
              is_subclass(pending->actual, pending->required))) {
            locate(pending->use);
            fail("type argument '%s' must %s '%s'", pending->actual->name.text,
                 pending->required->interface_type ? "implement" : "extend",
                 pending->bound.text);
        }
    }
}

