#include "parser_generic_internal.h"

static int same_type_pattern(TypePattern *left, TypePattern *right);

static int same_pattern_name(Token left, Token right) {
    if (!left.qualified && !right.qualified &&
        (equal(left.text, "List") || equal(left.text, "Map") ||
         equal(left.text, "Set") || equal(left.text, "NativeBuffer") ||
         equal(left.text, "NativeResource") || equal(left.text, "NativeView")))
        return equal(left.text, right.text);
    return equal(left.text, right.text) && token_module(left) == token_module(right);
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern);

static int same_pattern_arguments(TypeArgument *arguments, TypePattern *patterns) {
    while (arguments && patterns) {
        if (patterns->ownership || !same_concrete_pattern(arguments, 0, patterns))
            return 0;
        arguments = arguments->next;
        patterns = patterns->next;
    }
    return !arguments && !patterns;
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern) {
    if (pattern->parameter)
        return 0;
    Type type = argument->type;
    if (nullable)
        type = nullable_type(type);
    if (!type)
        return 0;
    if (pattern->owner_argument) {
        Type other = pattern->owner_argument->type;
        if (pattern->nullable)
            other = nullable_type(other);
        return type == other && argument->class_type == pattern->owner_argument->class_type;
    }
    if (pattern->nullable != has_nullable_storage(type))
        return 0;
    type = base_value_type(type);
    Token generic_name;
    TypeArgument *generic_arguments;
    if (argument->class_type) {
        if (generic_type_parts(OBJECT, argument->class_type, &generic_name, &generic_arguments))
            return same_pattern_name(generic_name, pattern->name) &&
                   same_pattern_arguments(generic_arguments, pattern->arguments);
        return !pattern->arguments && same_pattern_name(argument->class_type->name, pattern->name);
    }
    StructType *structure = struct_for_type(type);
    if (structure) {
        if (generic_type_parts(type, NULL, &generic_name, &generic_arguments))
            return same_pattern_name(generic_name, pattern->name) &&
                   same_pattern_arguments(generic_arguments, pattern->arguments);
        return !pattern->arguments && same_pattern_name(structure->name, pattern->name);
    }
    return !pattern->arguments && type_of(pattern->name.text) == type;
}

static int same_type_pattern(TypePattern *left, TypePattern *right) {
    if (left->ownership != right->ownership)
        return 0;
    if (left->owner_argument)
        return same_concrete_pattern(left->owner_argument, left->nullable, right);
    if (right->owner_argument)
        return same_concrete_pattern(right->owner_argument, right->nullable, left);
    if (left->nullable != right->nullable || left->parameter != right->parameter)
        return 0;
    if (left->parameter)
        return 1;
    Type left_builtin = type_of(left->name.text), right_builtin = type_of(right->name.text);
    if ((left_builtin || right_builtin) ? left_builtin != right_builtin :
        !same_pattern_name(left->name, right->name))
        return 0;
    left = left->arguments;
    right = right->arguments;
    while (left && right) {
        if (!same_type_pattern(left, right))
            return 0;
        left = left->next;
        right = right->next;
    }
    return !left && !right;
}

int generic_method_signature_matches(Function *left, Function *right) {
    GenericSignature *a = generic_method_signature(left), *b = generic_method_signature(right);
    if (!a || !b || a->type_count != b->type_count ||
        !same_type_pattern(a->result_pattern, b->result_pattern))
        return 0;
    Binding *first = a->function.parameters, *second = b->function.parameters;
    while (first && second) {
        if ((first->type == WEAK) != (second->type == WEAK) ||
            first->named_parameter != second->named_parameter ||
            (first->named_parameter && !equal(first->name, second->name)) ||
            !same_type_pattern(first->type_pattern, second->type_pattern))
            return 0;
        first = first->next;
        second = second->next;
    }
    return !first && !second;
}

static int has_constraint(TypeParameter *parameter, Constraint constraint) {
    for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
        if (entry->constraint == constraint && !entry->named_bound)
            return 1;
    return 0;
}

typedef struct ConstraintEvidence {
    unsigned parameter;
    Constraint constraint;
    TypePattern *bound;
    struct ConstraintEvidence *next;
} ConstraintEvidence;

typedef struct VisitedConstraintPattern {
    TypePattern *pattern;
    struct VisitedConstraintPattern *next;
} VisitedConstraintPattern;

typedef struct {
    ConstraintEvidence *evidence;
    VisitedConstraintPattern *visited;
} ConstraintEvidenceContext;

static int has_constraint_evidence(TypeParameter *parameter, unsigned index,
                                   Constraint constraint, ConstraintEvidence *evidence) {
    if (has_constraint(parameter, constraint))
        return 1;
    for (; evidence; evidence = evidence->next)
        if (evidence->parameter == index && evidence->constraint == constraint)
            return 1;
    return 0;
}

static int implies_builtin_constraint(TypeParameter *required, unsigned index,
                                      Constraint constraint, ConstraintEvidence *evidence) {
    if (constraint == OBJECT_CONSTRAINT)
        return required->object_constraint ||
               has_constraint_evidence(required, index, OBJECT_CONSTRAINT, evidence);
    if (required->object_constraint)
        return 0;
    int integer = has_constraint_evidence(required, index, INTEGER_CONSTRAINT, evidence);
    int numeric = integer || has_constraint_evidence(required, index, NUMERIC_CONSTRAINT, evidence);
    int hashable = integer || has_constraint_evidence(required, index, HASHABLE_CONSTRAINT, evidence);
    switch (constraint) {
    case VALUE_CONSTRAINT:
        return 1;
    case UNMANAGED_CONSTRAINT:
        return numeric || has_constraint_evidence(required, index, UNMANAGED_CONSTRAINT, evidence);
    case NUMERIC_CONSTRAINT:
        return numeric;
    case INTEGER_CONSTRAINT:
        return integer || (numeric && hashable && !map_key_supported(FLOAT) &&
                           !map_key_supported(FLOAT32));
    case HASHABLE_CONSTRAINT:
        return hashable;
    case OBJECT_CONSTRAINT:
        break;
    }
    return 0;
}

static TypePattern *constraint_pattern(GenericFunction *generic, TypeConstraint *constraint) {
    TypeArgument *placeholders = NULL, **tail = &placeholders;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next) {
        *tail = allocate(sizeof(**tail));
        tail = &(*tail)->next;
    }
    Parser bound = constraint->bound;
    bound.type_parameters = parser_combined_type_parameters(generic->parameters, generic->outer_parameters);
    bound.type_arguments = parser_combined_type_arguments(placeholders, generic->outer_arguments);
    bound.generic_inference_count = generic->signature.type_count;
    return parser_type_pattern(&bound, 0);
}

static Class *pattern_class(TypePattern *pattern) {
    if (pattern->parameter || pattern->owner_argument || pattern->nullable || pattern->ownership)
        return NULL;
    if (!pattern->arguments)
        return find_class(pattern->name);
    GenericClass *generic = parser_find_generic_class(pattern->name);
    if (!generic)
        return NULL;
    for (ClassSpecialization *entry = generic->specializations; entry; entry = entry->next)
        if (same_pattern_arguments(entry->arguments, pattern->arguments))
            return entry->type;
    return NULL;
}

static TypePattern *substitute_pattern(TypePattern *pattern, TypePattern *arguments) {
    TypePattern *source = pattern;
    if (pattern->parameter) {
        unsigned index = pattern->parameter;
        while (arguments && --index)
            arguments = arguments->next;
        if (!arguments || (pattern->nullable && arguments->nullable) ||
            (pattern->ownership && arguments->ownership))
            return NULL;
        source = arguments;
    }
    TypePattern *result = allocate(sizeof(*result));
    *result = *source;
    result->next = NULL;
    if (source != pattern) {
        if (pattern->nullable)
            result->nullable = 1;
        if (pattern->ownership)
            result->ownership = pattern->ownership;
        return result;
    }
    TypePattern **tail = &result->arguments;
    for (TypePattern *child = pattern->arguments; child; child = child->next) {
        *tail = substitute_pattern(child, arguments);
        if (!*tail)
            return NULL;
        tail = &(*tail)->next;
    }
    return result;
}

static void collect_constraint_evidence(ConstraintEvidenceContext *context,
                                        TypePattern *pattern, unsigned depth) {
    if (!pattern->arguments || depth >= 128)
        return;
    for (VisitedConstraintPattern *visited = context->visited; visited; visited = visited->next)
        if (same_type_pattern(visited->pattern, pattern))
            return;
    VisitedConstraintPattern *visited = allocate(sizeof(*visited));
    *visited = (VisitedConstraintPattern){pattern, context->visited};
    context->visited = visited;
    GenericClass *generic_class = parser_find_generic_class(pattern->name);
    GenericStruct *generic_struct = parser_find_generic_struct(pattern->name);
    TypeParameter *parameters = generic_class ? generic_class->parameters :
                                generic_struct ? generic_struct->parameters : NULL;
    unsigned count = 0;
    for (TypeParameter *parameter = parameters; parameter; parameter = parameter->next)
        count++;
    TypeParameter *parameter = parameters;
    for (TypePattern *argument = pattern->arguments; argument; argument = argument->next) {
        collect_constraint_evidence(context, argument, depth + 1);
        if (!parameter)
            continue;
        if (argument->parameter && !argument->nullable && !argument->ownership) {
            for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next) {
                TypePattern *bound = NULL;
                if (entry->named_bound) {
                    Parser parser = entry->bound;
                    parser.type_parameters = parameters;
                    parser.type_arguments = NULL;
                    parser.generic_inference_count = count;
                    bound = substitute_pattern(parser_type_pattern(&parser, 0), pattern->arguments);
                    if (!bound)
                        continue;
                }
                int duplicate = 0;
                for (ConstraintEvidence *prior = context->evidence; prior; prior = prior->next)
                    if (prior->parameter == argument->parameter &&
                        prior->constraint == entry->constraint &&
                        ((!prior->bound && !bound) ||
                         (prior->bound && bound && same_type_pattern(prior->bound, bound)))) {
                        duplicate = 1;
                        break;
                    }
                if (!duplicate) {
                    ConstraintEvidence *evidence = allocate(sizeof(*evidence));
                    *evidence = (ConstraintEvidence){argument->parameter, entry->constraint,
                                                     bound, context->evidence};
                    context->evidence = evidence;
                    if (bound)
                        collect_constraint_evidence(context, bound, depth + 1);
                }
            }
        }
        parameter = parameter->next;
    }
    if (generic_class && !generic_class->interface_type) {
        Parser header = generic_class->body;
        header.type_parameters = parameters;
        header.type_arguments = NULL;
        header.generic_inference_count = count;
        if (take(&header, "extends")) {
            TypePattern *base = substitute_pattern(parser_type_pattern(&header, 0), pattern->arguments);
            if (base)
                collect_constraint_evidence(context, base, depth + 1);
        }
        if (take(&header, "implements")) {
            do {
                TypePattern *interface = substitute_pattern(parser_type_pattern(&header, 0),
                                                            pattern->arguments);
                if (interface)
                    collect_constraint_evidence(context, interface, depth + 1);
            } while (take(&header, ","));
        }
    }
}

static int implies_named_bound_depth(TypePattern *required, TypePattern *implementation, unsigned depth) {
    if (same_type_pattern(required, implementation))
        return 1;
    Class *actual = pattern_class(required), *expected = pattern_class(implementation);
    if (actual && expected && actual->ordered && expected->ordered &&
        (expected->interface_type ? implements_interface(actual, expected) :
                                    is_subclass(actual, expected)))
        return 1;
    if (!required->arguments || depth >= 128)
        return 0;
    GenericClass *generic = parser_find_generic_class(required->name);
    if (!generic || generic->interface_type)
        return 0;
    Parser header = generic->body;
    header.type_parameters = generic->parameters;
    header.type_arguments = NULL;
    header.generic_inference_count = 0;
    for (TypeParameter *parameter = generic->parameters; parameter; parameter = parameter->next)
        header.generic_inference_count++;
    if (take(&header, "extends")) {
        TypePattern *base = substitute_pattern(parser_type_pattern(&header, 0), required->arguments);
        if (base && implies_named_bound_depth(base, implementation, depth + 1))
            return 1;
    }
    if (take(&header, "implements")) {
        do {
            TypePattern *interface = substitute_pattern(parser_type_pattern(&header, 0),
                                                        required->arguments);
            if (interface && implies_named_bound_depth(interface, implementation, depth + 1))
                return 1;
        } while (take(&header, ","));
    }
    return 0;
}

static int implies_named_bound(TypePattern *required, TypePattern *implementation) {
    return implies_named_bound_depth(required, implementation, 0);
}

GenericConstraintRelation generic_method_constraints_relation(Function *required, Function *implementation) {
    GenericFunction *a = parser_generic_method_template(required), *b = parser_generic_method_template(implementation);
    if (!a || !b || a->signature.type_count != b->signature.type_count)
        return GENERIC_CONSTRAINTS_INCOMPATIBLE;
    GenericConstraintRelation relation = GENERIC_CONSTRAINTS_COMPATIBLE;
    ConstraintEvidenceContext context = {0};
    for (TypeParameter *parameter = a->parameters; parameter; parameter = parameter->next)
        for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next)
            if (entry->named_bound)
                collect_constraint_evidence(&context, constraint_pattern(a, entry), 0);
    TypeParameter *source = a->parameters, *target = b->parameters;
    unsigned index = 1;
    for (; source && target; source = source->next, target = target->next, index++) {
        for (TypeConstraint *constraint = target->constraints; constraint; constraint = constraint->next) {
            if (!constraint->named_bound) {
                if (!implies_builtin_constraint(source, index, constraint->constraint, context.evidence))
                    return GENERIC_CONSTRAINTS_INCOMPATIBLE;
                continue;
            }
            if (!source->object_constraint)
                return GENERIC_CONSTRAINTS_INCOMPATIBLE;
            TypePattern *wanted = constraint_pattern(b, constraint);
            int matched = 0;
            for (TypeConstraint *entry = source->constraints; entry; entry = entry->next) {
                if (entry->named_bound &&
                    implies_named_bound(constraint_pattern(a, entry), wanted)) {
                    matched = 1;
                    break;
                }
            }
            for (ConstraintEvidence *evidence = context.evidence; !matched && evidence; evidence = evidence->next)
                if (evidence->parameter == index && evidence->bound &&
                    implies_named_bound(evidence->bound, wanted))
                    matched = 1;
            if (!matched)
                relation = GENERIC_CONSTRAINTS_UNKNOWN;
        }
    }
    return relation;
}

