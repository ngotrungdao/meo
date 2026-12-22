#include "parser_generic_internal.h"

static int same_type_pattern(TypePattern *left, TypePattern *right);

int same_pattern_name(Token left, Token right) {
    if (!left.qualified && !right.qualified &&
        (equal(left.text, "Sender") || equal(left.text, "Receiver") ||
         equal(left.text, "List") || equal(left.text, "Map") ||
         equal(left.text, "Set") || runtime_type_named(left.text, NULL)))
        return equal(left.text, right.text);
    return same_declaration_name(left, right);
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern, TypeArgument *slots);

int match_pattern_arguments(TypeArgument *arguments, TypePattern *patterns, TypeArgument *slots) {
    while (arguments && patterns) {
        if (patterns->ownership || !same_concrete_pattern(arguments, 0, patterns, slots))
            return 0;
        arguments = arguments->next;
        patterns = patterns->next;
    }
    return !arguments && !patterns;
}

static int same_concrete_pattern(TypeArgument *argument, int nullable, TypePattern *pattern, TypeArgument *slots) {
    /* Interface inference supplies tentative slots. Signature comparison
       supplies none, so a parameter never equals a fixed argument. */
    if (pattern->parameter) {
        if (!slots || (pattern->nullable && !has_nullable_storage(argument->type)))
            return 0;
        TypeArgument *slot = &slots[pattern->parameter - 1];
        Type value = pattern->nullable ? base_value_type(argument->type) : argument->type;
        if (slot->type)
            return argument_matches(slot, value, argument->class_type, argument->list_type);
        slot->type = value;
        slot->class_type = argument->class_type;
        slot->list_type = argument->list_type;
        return 1;
    }
    Type type = argument->type;
    if (nullable)
        type = nullable_type(type);
    if (!type)
        return 0;
    if (pattern->owner_argument) {
        Type other = pattern->owner_argument->type;
        if (pattern->nullable)
            other = nullable_type(other);
        return type == other && argument->class_type == pattern->owner_argument->class_type &&
               argument->list_type == pattern->owner_argument->list_type;
    }
    if (pattern->nullable != has_nullable_storage(type))
        return 0;
    type = base_value_type(type);
    Token generic_name;
    TypeArgument *generic_arguments;
    if (generic_type_parts(type, argument->class_type, &generic_name, &generic_arguments))
        return same_pattern_name(generic_name, pattern->name) &&
               match_pattern_arguments(generic_arguments, pattern->arguments, slots);
    if (argument->class_type)
        return !pattern->arguments && same_pattern_name(argument->class_type->name, pattern->name);
    StructType *structure = struct_for_type(type);
    if (structure)
        return !pattern->arguments && same_pattern_name(structure->name, pattern->name);
    return !pattern->arguments && type_of(pattern->name.text) == type;
}

static int same_type_pattern(TypePattern *left, TypePattern *right) {
    if (left->ownership != right->ownership)
        return 0;
    if (left->owner_argument)
        return same_concrete_pattern(left->owner_argument, left->nullable, right, NULL);
    if (right->owner_argument)
        return same_concrete_pattern(right->owner_argument, right->nullable, left, NULL);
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
        (a->function.type == WEAK) != (b->function.type == WEAK) ||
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

/* Declaration parsing, interface proofs and concrete diagnostics share
   the same vocabulary. Named bounds additionally carry a type pattern. */
static const BuiltinConstraint builtins[] = {
    { VALUE_CONSTRAINT, "value", "a value type" },
    { OBJECT_CONSTRAINT, "object", "a class or interface" },
    { UNMANAGED_CONSTRAINT, "unmanaged", "an unmanaged value" },
    { NUMERIC_CONSTRAINT, "numeric", "a numeric type" },
    { INTEGER_CONSTRAINT, "integer", "an integer type" },
    { HASHABLE_CONSTRAINT, "hashable", "a hashable type" },
    { MESSAGE_CONSTRAINT, "message", "a channel message" }
};

Constraint take_builtin_constraint(Parser *p) {
    for (size_t i = 0; i < sizeof builtins / sizeof *builtins; ++i)
        if (take(p, builtins[i].name))
            return builtins[i].kind;
    return ANY_CONSTRAINT;
}

const BuiltinConstraint *builtin_constraint(Constraint kind) {
    for (size_t i = 0; i < sizeof builtins / sizeof *builtins; ++i)
        if (kind == builtins[i].kind)
            return &builtins[i];
    fail("invalid generic constraint");
    return NULL;
}

unsigned implied_constraints(unsigned facts) {
    if (facts & ~OBJECT_CONSTRAINT)
        facts |= VALUE_CONSTRAINT;
    if (facts & INTEGER_CONSTRAINT)
        facts |= NUMERIC_CONSTRAINT | HASHABLE_CONSTRAINT;
    if (facts & NUMERIC_CONSTRAINT) {
        facts |= UNMANAGED_CONSTRAINT | MESSAGE_CONSTRAINT;
        if (!(facts & INTEGER_CONSTRAINT) && (facts & HASHABLE_CONSTRAINT) &&
            !map_key_supported(FLOAT) && !map_key_supported(FLOAT32))
            facts |= INTEGER_CONSTRAINT;
    }
    return facts;
}

/* Keep source order for diagnostics. Remove a bound only if the remaining
   conjunction proves it. Named bounds imply object but are not interchangeable. */
void normalize_constraints(TypeParameter *parameter) {
    TypeConstraint **link = &parameter->constraints;
    while (*link) {
        TypeConstraint *candidate = *link;
        unsigned rest = 0;
        for (TypeConstraint *other = parameter->constraints; other; other = other->next)
            if (other != candidate)
                rest |= other->constraint;
        if (!candidate->named_bound && (implied_constraints(rest) & candidate->constraint))
            *link = candidate->next;
        else
            link = &candidate->next;
    }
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

static TypePattern *constraint_pattern(GenericFunction *generic, TypeConstraint *constraint) {
    if (constraint->pattern && !generic->outer_parameters)
        return constraint->pattern;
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
    for (Specialization *entry = generic->specializations; entry; entry = entry->next)
        if (match_pattern_arguments(entry->arguments, pattern->arguments, NULL))
            return entry->result.class_type;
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

/* Express a callable alias in the enclosing generic declaration's slots.
   Reuse the same substitution rules as nested named constraints. */
GenericSignature *callable_pattern(TypePattern *pattern) {
    GenericStruct *alias = parser_find_generic_struct(pattern->name);
    if (!alias || !alias->callable)
        return NULL;
    Parser parser = alias->body;
    parser.type_parameters = alias->parameters;
    parser.type_arguments = NULL;
    parser.generic_inference_count = 0;
    for (TypeParameter *p = alias->parameters; p; p = p->next)
        ++parser.generic_inference_count;
    GenericSignature *signature = allocate(sizeof(*signature));
    signature->function.name = alias->name;
    signature->function.type = take(&parser, "weak") ? WEAK : INVALID;
    signature->result_pattern = substitute_pattern(parser_type_pattern(&parser, 0), pattern->arguments);
    require(&parser, "Function");
    require(&parser, "(");
    Binding **tail = &signature->function.parameters;
    if (!take(&parser, ")")) {
        do {
            Binding *parameter = allocate(sizeof(*parameter));
            parameter->type = take(&parser, "weak") ? WEAK : INVALID;
            parameter->type_pattern = substitute_pattern(parser_type_pattern(&parser, 0), pattern->arguments);
            *tail = parameter;
            tail = &parameter->next;
        } while (take(&parser, ","));
        require(&parser, ")");
    }
    return signature;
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
        if (argument->parameter && !argument->ownership) {
            for (TypeConstraint *entry = parameter->constraints; entry; entry = entry->next) {
                /* Nullable storage preserves these payload requirements.
                   It never supplies a numeric or object proof. */
                if (argument->nullable && !(entry->constraint &
                    (VALUE_CONSTRAINT | UNMANAGED_CONSTRAINT | HASHABLE_CONSTRAINT | MESSAGE_CONSTRAINT)))
                    continue;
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

/* Validate the shape of a bound even if its template is never called.
   A dependent slot can narrow value to integer, but cannot change family. */
static void check_bound_arguments(TypePattern *pattern, TypeParameter *scope, int root) {
    Token name = pattern->name;
    GenericClass *object = parser_find_generic_class(name);
    GenericStruct *value = root ? NULL : parser_find_generic_struct(name);
    if (!object && !value) {
        locate(name);
        fail("unknown generic class or interface '%s'", name.text);
    }
    require_visible(name, object ? object->exported : value->exported);
    TypeParameter *slot = object ? object->parameters : value->parameters;
    TypePattern *arg = pattern->arguments;
    for (; slot && arg; slot = slot->next, arg = arg->next) {
        locate(arg->name);
        if (arg->nullable && (slot->capabilities & (OBJECT_CONSTRAINT | NUMERIC_CONSTRAINT)))
            fail("nullable argument cannot satisfy constraint on '%s'", slot->name.text);
        if (arg->parameter) {
            TypeParameter *source = scope;
            for (unsigned index = 1; index < arg->parameter; ++index)
                source = source->next;
            if ((slot->capabilities ^ source->capabilities) & OBJECT_CONSTRAINT)
                fail("dependent bound for '%s' conflicts with its ownership family", source->name.text);
        } else if (arg->arguments) {
            if (equal(arg->name.text, "Sender") || equal(arg->name.text, "Receiver")) {
                if (arg->arguments->next || (slot->capabilities &
                    (OBJECT_CONSTRAINT | NUMERIC_CONSTRAINT | MESSAGE_CONSTRAINT)))
                    fail("endpoint cannot satisfy constraint on '%s'", slot->name.text);
                continue;
            }
            check_bound_arguments(arg, scope, 0);
            GenericClass *nested = parser_find_generic_class(arg->name);
            if ((slot->capabilities & NUMERIC_CONSTRAINT) ||
                (!!nested != !!(slot->capabilities & OBJECT_CONSTRAINT)))
                fail("nested type '%s' cannot satisfy constraint on '%s'", arg->name.text, slot->name.text);
        } else {
            Type type = type_of(arg->name.text);
            if (type == VOID || is_native_pointer(type))
                fail("invalid generic argument '%s' in constraint", arg->name.text);
            TypeParameter single = *slot;
            single.next = NULL;
            TypeArgument concrete = {.type = type};
            if (!type) {
                StructType *structure = find_struct(arg->name);
                if (structure && structure->defined) {
                    require_visible(arg->name, structure->exported);
                    concrete.type = structure->type;
                } else {
                    concrete.class_type = require_class(arg->name);
                    concrete.type = OBJECT;
                }
            }
            if (arg->nullable) {
                concrete.type = nullable_type(concrete.type);
                if (!concrete.type)
                    fail("only value types can be marked nullable");
            }
            parser_validate_type_arguments(name, &single, &concrete);
            for (TypeConstraint *entry = slot->constraints; entry; entry = entry->next) {
                if (!entry->named_bound)
                    continue;
                Parser bound = entry->bound;
                bound.type_parameters = NULL;
                bound.type_arguments = NULL;
                Token required = parser_named_type(&bound);
                if (equal(bound.token.text, "<"))
                    continue; /* Checked with the complete concrete tuple. */
                check_named_constraint(arg->name, required, concrete.class_type, require_class(required));
            }
        }
    }
    if (slot || arg) {
        locate(name);
        fail("wrong number of type arguments to '%s'", name.text);
    }
}

/* A concrete class has one base chain. Compare template names as well as
   resolved classes so unrelated bounds fail even before instantiation.
   Open tuples on the same chain still require the concrete invariant check. */
static int possible_base(TypePattern *child, TypePattern *parent) {
    Class *actual = pattern_class(child), *expected = pattern_class(parent);
    if (actual && expected && actual->ordered && expected->ordered)
        return is_subclass(actual, expected);
    Token name = child->name;
    for (unsigned depth = 0; depth < 128; ++depth) {
        if (same_pattern_name(name, parent->name))
            return 1;
        GenericClass *generic = parser_find_generic_class(name);
        if (generic) {
            Parser header = generic->body;
            if (!take(&header, "extends"))
                return 0;
            name = parser_named_type(&header);
        } else {
            Class *type = find_class(name);
            if (!type || !type->ordered)
                return 1;
            if (!type->base)
                return 0;
            name = type->base->generic_instance ? type->base->generic_instance->name : type->base->name;
        }
    }
    return 1;
}

static void check_base(TypeParameter *parameter, TypePattern **base, TypePattern *pattern) {
    GenericClass *generic = parser_find_generic_class(pattern->name);
    Class *type = generic ? NULL : find_class(pattern->name);
    if (generic ? generic->interface_type : !type || type->interface_type)
        return;
    if (!*base || possible_base(pattern, *base))
        *base = pattern;
    else if (!possible_base(*base, pattern)) {
        locate(parameter->name);
        fail("type parameter '%s' has incompatible class bounds '%s' and '%s'",
             parameter->name.text, (*base)->name.text, pattern->name.text);
    }
}

void validate_bound_patterns(TypeParameter *parameters, TypeParameter *outer) {
    TypeParameter *scope = outer ? parser_combined_type_parameters(parameters, outer) : parameters;
    unsigned count = 0;
    for (TypeParameter *p = scope; p; p = p->next)
        ++count;
    ConstraintEvidenceContext context = {0};
    for (TypeParameter *p = parameters; p; p = p->next) {
        TypeConstraint **link = &p->constraints;
        while (*link) {
            TypeConstraint *entry = *link;
            if (!entry->named_bound) {
                link = &entry->next;
                continue;
            }
            Parser parser = entry->bound;
            parser.type_parameters = scope;
            parser.type_arguments = NULL;
            parser.generic_inference_count = count;
            TypePattern *pattern = parser_type_pattern(&parser, 0);
            if (pattern->nullable) {
                locate(pattern->name);
                fail("a class or interface constraint cannot be nullable");
            }
            if (pattern->arguments)
                check_bound_arguments(pattern, scope, 1);
            else
                require_class(pattern->name);
            TypeConstraint *prior = p->constraints;
            while (prior != entry && (!prior->named_bound || !same_type_pattern(prior->pattern, pattern)))
                prior = prior->next;
            if (prior != entry) {
                *link = entry->next;
                continue;
            }
            entry->pattern = pattern;
            collect_constraint_evidence(&context, pattern, 0);
            link = &entry->next;
        }
    }
    unsigned index = 1;
    for (TypeParameter *p = parameters; p; p = p->next, ++index) {
        TypePattern *base = NULL;
        for (TypeConstraint *entry = p->constraints; entry; entry = entry->next)
            if (entry->named_bound)
                check_base(p, &base, entry->pattern);
        for (ConstraintEvidence *e = context.evidence; e; e = e->next) {
            if (e->parameter != index)
                continue;
            if ((p->capabilities & OBJECT_CONSTRAINT) != (e->constraint & OBJECT_CONSTRAINT)) {
                locate(p->name);
                fail("dependent bound for '%s' conflicts with its ownership family", p->name.text);
            }
            if (e->bound)
                check_base(p, &base, e->bound);
        }
    }
}

static int implies_named_bound_depth(TypePattern *required, TypePattern *implementation, unsigned depth) {
    if (same_type_pattern(required, implementation))
        return 1;
    Class *actual = pattern_class(required), *expected = pattern_class(implementation);
    if (actual && expected && actual->ordered && expected->ordered &&
        reference_assignable(actual, expected))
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
        /* A collection source needs the same weak binding shape in every target. */
        for (unsigned n = 0; n < 2; ++n)
            if (source->iterable_items[n] != target->iterable_items[n])
                return GENERIC_CONSTRAINTS_INCOMPATIBLE;
        unsigned facts = source->capabilities;
        for (ConstraintEvidence *e = context.evidence; e; e = e->next)
            if (e->parameter == index)
                facts |= e->constraint;
        /* A dependent bound cannot change the ownership family. */
        facts = source->capabilities & OBJECT_CONSTRAINT ? OBJECT_CONSTRAINT : implied_constraints(facts);
        for (TypeConstraint *constraint = target->constraints; constraint; constraint = constraint->next) {
            if (!constraint->named_bound) {
                if (!(facts & constraint->constraint))
                    return GENERIC_CONSTRAINTS_INCOMPATIBLE;
                continue;
            }
            if (!(source->capabilities & OBJECT_CONSTRAINT))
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

