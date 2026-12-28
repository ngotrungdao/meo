#include "sema_internal.h"

void require_positional_arguments(Expression *call) {
    for (Expression *arg = call->arguments; arg; arg = arg->next) {
        if (arg->argument_label) {
            locate(arg->token);
            fail("'%s' does not accept named arguments", call->token.text);
        }
    }
}

CallArgument *bind_call_arguments(Expression *argument, Function *function, unsigned count) {
    CallArgument *bound = allocate(count * sizeof(*bound));
    unsigned char *seen = allocate(count);
    Binding *positional = function->parameters;
    unsigned position = 0;
    int started_named = 0;
    for (unsigned order = 0; argument; argument = argument->next, order++) {
        Binding *parameter = NULL;
        unsigned index = 0;
        if (argument->argument_label) {
            for (Binding *candidate = function->parameters; candidate; candidate = candidate->next, ++index) {
                if (candidate->named_parameter && equal(candidate->name, argument->argument_label)) {
                    parameter = candidate;
                    started_named = 1;
                    break;
                }
            }
            if (!parameter) {
                locate(argument->token);
                fail("unknown named argument '%s' to '%s'", argument->argument_label, function->name.text);
            }
        } else {
            if (started_named || (positional && positional->named_parameter)) {
                locate(argument->token);
                fail("expected a named argument to '%s'", function->name.text);
            }
            if (!positional) {
                locate(argument->token);
                fail("too many arguments to '%s'", function->name.text);
            }
            parameter = positional;
            index = position++;
            positional = positional->next;
        }
        if (seen[index]) {
            locate(argument->token);
            fail("duplicate argument '%s' to '%s'", parameter->name, function->name.text);
        }
        if (argument->argument_label_token)
            semantic_observe(MEO_SEMANTIC_LOCAL_REFERENCE, argument->argument_label_token,
                             parameter->type, parameter, function);
        seen[index] = 1;
        bound[order] = (CallArgument){argument, parameter, index};
    }
    unsigned index = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
        if (!seen[index]) {
            if (parameter->named_parameter)
                fail("missing named argument '%s' to '%s'", parameter->name, function->name.text);
            fail("too few arguments to '%s'", function->name.text);
        }
    }
    return bound;
}

/* An expression made entirely of numeric literals has a default, but
   its width remains open until a parameter or destination supplies one. */
Type numeric_default(Expression *input) {
    if (!input)
        return INVALID;
    if (input->kind == NEGATE)
        return numeric_default(input->left);
    if (input->kind == LITERAL && input->token.kind == NUMBER)
        return has_fractional_literal(input) ? FLOAT : INTEGER;
    if (input->kind == BINARY) {
        const char *op = input->token.text;
        if (!(equal(op, "+") || equal(op, "-") || equal(op, "*") || equal(op, "/") || equal(op, "%")))
            return INVALID;
        Type left = numeric_default(input->left), right = numeric_default(input->right);
        if (left && right)
            return left == FLOAT || right == FLOAT ? FLOAT : INTEGER;
    }
    if (input->kind == SWITCH_EXPRESSION && input->switch_arms) {
        Type result = INTEGER;
        for (SwitchArm *arm = input->switch_arms; arm; arm = arm->next) {
            Type type = numeric_default(arm->result);
            if (!type)
                return INVALID;
            if (type == FLOAT)
                result = FLOAT;
        }
        return result;
    }
    return INVALID;
}

static void merge_inferred_type(Type *slot, Type type, Expression *call) {
    if (type == INVALID)
        return;
    locate(call->token);
    if (!value_type_candidate(type))
        fail("generic type arguments must be value types");
    if (*slot && *slot != type)
        fail("conflicting inferred types %s and %s for '%s'; use matching arguments or an explicit conversion",
             type_name(*slot), type_name(type), call->token.text);
    *slot = type;
}

static void merge_inferred_class(TypeArgument *slot, Class *type, Expression *call) {
    if (!type)
        fail("weak generic parameter requires a class or interface reference");
    if (slot->type && !argument_matches(slot, OBJECT, type, LIST_NONE)) {
        locate(call->token);
        fail("conflicting inferred class types %s and %s for '%s'",
             slot->class_type ? slot->class_type->name.text : type_name(slot->type),
             type->name.text, call->token.text);
    }
    slot->type = OBJECT;
    slot->class_type = type;
}

static int matches_generic(TypePattern *pattern, Type type, Class *referent,
                           TypeArgument **actual) {
    Token name = {0};
    return generic_type_parts(type, referent, &name, actual) &&
           same_pattern_name(name, pattern->name);
}

/* Only an outer weak parameter permits a subtype conversion. Nested
   arguments, callable signatures and collection elements stay invariant. */
static void add_candidate(TypePattern *pattern, Class *type, const TypeView **matches) {
    TypeArgument *actual;
    if (!type || !matches_generic(pattern, OBJECT, type, &actual)) return;
    for (const TypeView *v = *matches; v; v = v->next)
        if (v->type == type) return;
    TypeView *candidate = allocate(sizeof(*candidate));
    *candidate = (TypeView){type, *matches};
    *matches = candidate;
}

static Class *inference_view(TypePattern *pattern, Binding *source, const TypeView **pending) {
    const TypeView *matches = NULL;
    TypeView primary = {source->class_type, source->other_views};
    for (const TypeView *v = &primary; v; v = v->next)
        for (Class *base = v->type; base; base = base->base) {
            add_candidate(pattern, base, &matches);
            for (InterfaceLink *link = base->interfaces; link; link = link->next)
                add_candidate(pattern, link->type, &matches);
        }
    if (matches && !matches->next) return matches->type;
    *pending = matches;
    return NULL;
}

static void infer_pattern(TypePattern *pattern, Type type, Class *referent,
                          TypeArgument *arguments, Expression *call) {
    if (!pattern)
        return;
    if (pattern->ownership) {
        if (type != pattern->ownership)
            fail("generic collection argument has incompatible element ownership");
        type = OBJECT;
    } else if (type == WEAK || type == EMBEDDED) {
        fail("generic collection argument requires a value element");
    }
    if (pattern->parameter) {
        TypeArgument *slot = &arguments[pattern->parameter - 1];
        if (type == OBJECT) {
            merge_inferred_class(slot, referent, call);
        } else {
            if (pattern->nullable) {
                if (!has_nullable_storage(type))
                    fail("generic collection argument requires a nullable element");
                type = base_value_type(type);
            }
            merge_inferred_type(&slot->type, type, call);
        }
        return;
    }
    if (!pattern->arguments)
        return;
    TypeArgument *actual = NULL;
    if (!matches_generic(pattern, type, referent, &actual))
        fail("generic collection argument has incompatible element type");
    TypePattern *child = pattern->arguments;
    while (child && actual) {
        infer_pattern(child, actual->type, actual->class_type, arguments, call);
        child = child->next;
        actual = actual->next;
    }
    if (child || actual)
        fail("generic collection argument has incompatible element type");
}

static void infer_collection_shape(TypePattern *pattern, int tag, Class *leaf,
                                   TypeArgument *arguments, Expression *call) {
    CollectionShape shape = collection_shape(tag, leaf);
    if (!shape.count || !equal(pattern->name.text, shape.name))
        fail("generic collection argument has incompatible element type");
    TypePattern *part = pattern->arguments;
    for (unsigned i = 0; i < shape.count; ++i, part = part->next) {
        CollectionMember member = shape.members[i];
        if (!part)
            fail("generic collection argument has incompatible element type");
        if (member.child) {
            if (part->ownership != member.type)
                fail("generic collection argument has incompatible element ownership");
            infer_collection_shape(part, member.child, member.referent, arguments, call);
        } else {
            infer_pattern(part, member.type, member.referent, arguments, call);
        }
    }
    if (part)
        fail("generic collection argument has incompatible element type");
}

/* Signature positions can accept an unwrapped value for T?. Collection
   elements instead require exact nullable storage in infer_pattern. */
static void infer_position(TypePattern *pattern, Type actual, Class *referent,
                           TypeArgument *arguments, Expression *call) {
    if (!pattern || actual == INVALID)
        return;
    if (actual == WEAK)
        actual = OBJECT;
    if (pattern->parameter && pattern->nullable) {
        merge_inferred_type(&arguments[pattern->parameter - 1].type, base_value_type(actual), call);
        return;
    }
    infer_pattern(pattern, actual, referent, arguments, call);
}

typedef struct {
    TypeArgument *slots;
    Type *literals;
} Inference;

static void suggest_literal(Type *slot, Type type);
static void project_result(TypePattern *target, Inference *outer, TypePattern *source,
                           Inference *inner, Expression *call);
static Function *finish_specialization(Expression *call, Function *method, TypeArgument *arguments);

/* Only inspect typed parameters and a direct return expression. Never
   execute a closure or retain its receiver to discover its signature. */
static int deferred_input(Expression *input, TypePattern *target, Inference *outer, Expression *call);

static Type lambda_return(Function *lambda, TypePattern *result, Inference *state,
                          Class **referent, Expression *call) {
    Statement *body = lambda->body;
    if (!body || body->next || body->kind != RETURN || !body->value || is_null_literal(body->value))
        return INVALID;
    Expression *value = body->value;
    Type literal = numeric_default(value);
    if (literal && result && result->parameter) {
        suggest_literal(&state->literals[result->parameter - 1], literal);
        return INVALID;
    }
    SemanticScope scope = enter_lambda_scope(lambda);
    Type type = deferred_input(value, result, state, call) ? INVALID : expression_value_type(value);
    if (type == WEAK) {
        Binding *weak = lookup_binding(value);
        *referent = weak ? weak->class_type : NULL;
    }
    restore_scope(scope);
    return type;
}

/* Propagate concrete positions between two open signatures. Unknown
   positions stay open until another argument or the result fixes them. */
static void fixed_position(TypePattern *source, TypePattern *target,
                           TypeArgument *arguments, Expression *call) {
    if (!source || source->parameter || source->arguments)
        return;
    Type type = type_of(source->name.text);
    Class *owner = NULL;
    if (source->owner_argument) {
        type = source->owner_argument->type;
        owner = source->owner_argument->class_type;
    } else if (!type) {
        StructType *structure = find_struct(source->name);
        if (structure)
            type = structure->type;
        else if ((owner = find_class(source->name)) != NULL)
            type = OBJECT;
    }
    if (type && type != VOID)
        infer_position(target, source->nullable ? nullable_type(type) : type, owner, arguments, call);
}

static void infer_open_reference(GenericSignature *alias, GenericSignature *generic,
                                 Inference *outer, Expression *call) {
    Inference inner = {allocate(generic->type_count * sizeof(TypeArgument)),
                       allocate(generic->type_count * sizeof(Type))};
    Binding *a = alias->function.parameters, *b = generic->function.parameters;
    for (; a && b; a = a->next, b = b->next) {
        fixed_position(a->type_pattern, b->type_pattern, inner.slots, call);
        fixed_position(b->type_pattern, a->type_pattern, outer->slots, call);
    }
    if (a || b)
        fail("callable argument does not match arity of '%s'", alias->function.name.text);
    fixed_position(alias->result_pattern, generic->result_pattern, inner.slots, call);
    fixed_position(generic->result_pattern, alias->result_pattern, outer->slots, call);
    a = alias->function.parameters;
    b = generic->function.parameters;
    for (; a && b; a = a->next, b = b->next)
        project_result(a->type_pattern, outer, b->type_pattern, &inner, call);
    project_result(alias->result_pattern, outer, generic->result_pattern, &inner, call);
}

static int infer_callable_input(TypePattern *pattern, Expression *input, Inference *state,
                                Expression *call) {
    if (input->kind != LAMBDA && input->kind != FIELD &&
        (input->kind != VARIABLE || find_local(input->token.text)))
        return 0;
    GenericSignature *alias = callable_pattern(pattern);
    if (!alias)
        return 0;
    Binding *formal = alias->function.parameters;
    Function *actual = NULL;
    if (input->kind == LAMBDA) {
        actual = input->lambda;
    } else if (input->kind == FIELD) {
        Binding *receiver = NULL;
        actual = resolve_bound_method(input, &receiver);
        if (!actual)
            return 0;
        if (actual->generic_template) {
            if (!input->type_arguments) {
                infer_open_reference(alias, generic_method_signature(actual), state, call);
                return 1;
            }
            actual = finish_specialization(input, actual, input->type_arguments);
        }
    } else if (input->type_arguments) {
        actual = finish_specialization(input, NULL, input->type_arguments);
    } else {
        actual = find_function_with_arity(input->token, parameter_count(&alias->function));
        if (!actual) {
            GenericSignature *generic = generic_signature(input->token);
            if (generic)
                infer_open_reference(alias, generic, state, call);
            return 1;
        }
        require_visible(input->token, actual->exported);
    }
    Binding *p = actual->parameters;
    for (; p && formal; p = p->next, formal = formal->next) {
        if (p->type == WEAK && !p->class_type && !p->list_type && !p->runtime_type)
            p->class_type = require_class(p->class_name);
        if ((formal->type == WEAK) == (p->type == WEAK))
            infer_position(formal->type_pattern, p->type, p->class_type, state->slots, call);
    }
    if (p || formal)
        fail("callable argument does not match arity of '%s'", alias->function.name.text);
    Class *referent = actual->result_class;
    Type result = input->kind == LAMBDA ? lambda_return(actual, alias->result_pattern, state, &referent, call) :
                                         actual->type;
    if (result != INVALID && result != VOID && (result != WEAK || referent) &&
        ((result == WEAK) == (alias->function.type == WEAK)))
        infer_position(alias->result_pattern, result, referent, state->slots, call);
    return 1;
}

/* Resolve competing views only after collecting independent evidence.
   A rejected candidate must leave no bindings behind. */
static int resolve_views(const TypeView **views, CallArgument *bound, unsigned count,
                         TypeArgument *arguments, unsigned width, Expression *call, int required) {
    TypeArgument *trial = NULL;
    TypePattern *unresolved;
    int progress;
    do {
        progress = 0;
        unresolved = NULL;
        for (unsigned i = 0; i < count; ++i) {
            if (!views[i])
                continue;
            if (!trial)
                trial = allocate(width * sizeof(*trial));
            TypePattern *pattern = bound[i].parameter->type_pattern;
            Class *match = NULL;
            int ambiguous = 0;
            for (const TypeView *v = views[i]; v; v = v->next) {
                TypeArgument *actual;
                if (!matches_generic(pattern, OBJECT, v->type, &actual)) continue;
                for (unsigned j = 0; j < width; ++j)
                    trial[j] = arguments[j];
                if (!match_pattern_arguments(actual, pattern->arguments, trial)) continue;
                if (match) {
                    ambiguous = 1;
                    break;
                }
                match = v->type;
            }
            if (ambiguous) {
                unresolved = pattern;
                continue;
            }
            if (!match) {
                if (!required)
                    return 0;
                locate(call->token);
                fail("no matching specialization of '%s' for '%s'", pattern->name.text, call->token.text);
            }
            infer_position(pattern, WEAK, match, arguments, call);
            views[i] = NULL;
            progress = 1;
        }
    } while (progress && unresolved);
    if (unresolved && required) {
        locate(call->token);
        fail("ambiguous specialization of '%s' for '%s'; supply type arguments explicitly",
             unresolved->name.text, call->token.text);
    }
    return !unresolved;
}

static void infer_input(Binding *parameter, Expression *input, Inference *state, Expression *call,
                        const TypeView **pending_view) {
    TypeArgument *arguments = state->slots;
    TypePattern *pattern = parameter->type_pattern;
    if (!pattern || is_null_literal(input) || (!pattern->parameter && !pattern->arguments))
        return;
    if (parameter->type == WEAK) {
        int collection = equal(pattern->name.text, "List") || equal(pattern->name.text, "Map") ||
                         equal(pattern->name.text, "Set");
        if (!pattern->parameter && !collection && generic_class_export(pattern->name) < 0)
            return;
        locate(input->token);
        Binding *source = object_binding(input);
        if (collection) {
            infer_collection_shape(pattern, source->list_type, source->class_type, arguments, call);
            return;
        }
        check_generic_reference(input->token, source->runtime_type, source->class_type,
                                source->list_type, parameter->iterable_items[0]);
        if (parameter->iterable_items[0]) {
            TypeArgument *slot = &arguments[pattern->parameter - 1];
            if (slot->type && !argument_matches(slot, OBJECT, source->class_type, source->list_type))
                fail("conflicting inferred iterable sources");
            slot->type = OBJECT;
            slot->class_type = source->class_type;
            slot->list_type = source->list_type;
            CollectionShape shape = iterable_shape(slot->list_type, slot->class_type,
                                                   parameter->iterable_items[1] ? 2 : 1);
            for (unsigned i = 0; i < shape.count; ++i) {
                CollectionMember item = shape.members[i];
                TypeArgument *element = &arguments[parameter->iterable_items[i] - 1];
                if (item.type == WEAK)
                    merge_inferred_class(element, item.referent, call);
                else
                    merge_inferred_type(&element->type, item.type, call);
            }
            return;
        }
        Class *view = pattern->parameter ? source->class_type :
                      inference_view(pattern, source, pending_view);
        if (pattern->parameter || view)
            infer_position(pattern, WEAK, view, arguments, call);
        return;
    }
    if (!pattern->parameter) {
        int endpoint = !pattern->name.qualified &&
                       (equal(pattern->name.text, "Sender") || equal(pattern->name.text, "Receiver"));
        if (!endpoint && (generic_struct_export(pattern->name) < 0 ||
                          infer_callable_input(pattern, input, state, call)))
            return;
    }
    infer_position(pattern, expression_value_type(input), NULL, arguments, call);
}

/* Preliminary flow can project a weak result without specializing a call.
   Use the ordinary label binder and invariant type slots. An unresolved
   input can take its context from another argument, never from a guess. */
Class *declared_generic_result(Expression *call, GenericSignature *sig,
                               CollectionMember (*source)(Expression *)) {
    unsigned slot = sig->result_parameter;
    TypeArgument *args = call->type_arguments ? call->type_arguments : call->left->type_arguments;
    if (args) {
        for (unsigned i = 1; args && i < slot; ++i) args = args->next;
        return args ? args->class_type : NULL;
    }
    unsigned count = parameter_count(&sig->function);
    CallArgument *bound = bind_call_arguments(call->arguments, &sig->function, count);
    TypeArgument *slots = allocate(sig->type_count * sizeof(*slots));
    TypeArgument *result = &slots[slot - 1];
    for (unsigned i = 0; i < count; ++i) {
        TypePattern *pattern = bound[i].parameter->type_pattern;
        if (!pattern || pattern->parameter != slot) continue;
        CollectionMember input = source(bound[i].input);
        if (input.child) return NULL;
        Class *type = input.referent;
        if (!type) continue;
        if (result->type && result->class_type != type) return NULL;
        infer_position(pattern, WEAK, type, slots, call);
    }
    return result->class_type;
}

static Function *finish_specialization(Expression *call, Function *method, TypeArgument *arguments) {
    Function *function = method ? specialize_method_call(call, method, arguments) :
                                  specialize_call(call, arguments);
    validate_specializations();
    return function;
}

/* Calls, constructors and callable references all infer into indexed slots.
   Only a complete tuple may enter the specialization cache. */
static int complete_tuple(TypeArgument *arguments, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        if (!arguments[i].type)
            return 0;
        if (i + 1 < count)
            arguments[i].next = &arguments[i + 1];
    }
    return 1;
}

Function *specialize_reference(Expression *expression, Function *method, StructType *callable) {
    if (expression->specialization)
        return expression->specialization;
    if (expression->type_arguments)
        return finish_specialization(expression, method, expression->type_arguments);
    GenericSignature *signature = method ? generic_method_signature(method) : generic_signature(expression->token);
    TypeArgument *arguments = allocate(signature->type_count * sizeof(*arguments));
    Binding *parameter = signature->function.parameters;
    CallableParameter *actual = callable->callable_parameters;
    for (; parameter && actual; parameter = parameter->next, actual = actual->next) {
        if (parameter->named_parameter || (parameter->type == WEAK) != (actual->type == WEAK))
            fail("%s '%s' does not match callable '%s'", method ? "method" : "function",
                 expression->token.text, callable->name.text);
        infer_position(parameter->type_pattern, actual->type, actual->class_type, arguments, expression);
    }
    if (parameter || actual || (signature->function.type == WEAK) != (callable->callable_result == WEAK))
        fail("%s '%s' does not match callable '%s'", method ? "method" : "function",
             expression->token.text, callable->name.text);
    infer_position(signature->result_pattern, callable->callable_result,
                   callable->callable_result_class, arguments, expression);
    if (!complete_tuple(arguments, signature->type_count))
        fail("cannot infer type arguments for %s '%s' from callable '%s'",
             method ? "method" : "function", expression->token.text, callable->name.text);
    return finish_specialization(expression, method, arguments);
}

static TypeArgument *infer_arguments(Expression *call, GenericSignature *signature,
                                     Type expected, Class *expected_class, int required, Inference *probe);

static void report_invalid_generic_arguments(Expression *call) {
    for (Expression *argument = call->arguments; argument; argument = argument->next) {
        if (argument->kind == TRANSFER)
            fail("transfer is only supported for a native transfer parameter");
        if (argument->kind != CALL)
            continue;
        Function *target = find_function_call(argument);
        if (!target) target = find_function(argument->token);
        if (target && !target->generic_template)
            bind_call_arguments(argument->arguments, target, parameter_count(target));
    }
}

static StructType *finish_constructor(Expression *call, TypeArgument *arguments) {
    Token name = inferred_type_use(call->token, arguments);
    StructType *result = resolve_generic_struct(name.generic_type);
    validate_specializations();
    call->token = name;
    if (call->left && call->left->kind == VARIABLE)
        call->left->token = name;
    return result;
}

static GenericSignature *constructor_signature(Expression *call) {
    if (call->token.generic_type || call->type_arguments ||
        (call->left && (call->left->kind != VARIABLE || call->left->token.generic_type ||
                        call->left->type_arguments || find_local(call->left->token.text))))
        return NULL;
    return generic_struct_signature(call->token);
}

StructType *infer_struct_constructor(Expression *call, Type expected, int required) {
    GenericSignature *signature = constructor_signature(call);
    if (!signature)
        return NULL;
    require_visible(call->token, signature->function.exported);
    TypeArgument *arguments = infer_arguments(call, signature, expected, NULL, required, NULL);
    return arguments ? finish_constructor(call, arguments) : NULL;
}

/* Try nested calls without choosing literal widths. When a tuple remains
   open, the enclosing signature can supply the missing types on discovery. */
static void suggest_literal(Type *slot, Type type) {
    if (!*slot || type == FLOAT)
        *slot = type;
}

/* An incomplete result such as Pair<unknown, string> can still solve
   the second variable in Pair<T, U>. Keep literal defaults tentative. */
static void project_result(TypePattern *target, Inference *outer, TypePattern *source,
                           Inference *inner, Expression *call) {
    if (!source || !target)
        return;
    if (source->parameter) {
        unsigned index = source->parameter - 1;
        TypeArgument *slot = &inner->slots[index];
        if (slot->type) {
            Type type = source->nullable ? nullable_type(slot->type) : slot->type;
            infer_position(target, type, slot->class_type, outer->slots, call);
        } else if (target->parameter && (!source->nullable || target->nullable)) {
            suggest_literal(&outer->literals[target->parameter - 1], inner->literals[index]);
        }
        return;
    }
    if (!target->arguments || !source->arguments ||
        !same_pattern_name(target->name, source->name))
        return;
    TypePattern *left = target->arguments, *right = source->arguments;
    for (; left && right; left = left->next, right = right->next)
        project_result(left, outer, right, inner, call);
}

static int deferred_input(Expression *input, TypePattern *target, Inference *outer, Expression *call) {
    if (input->specialization || input->type_arguments)
        return 0;
    GenericSignature *signature = NULL;
    Function *method = NULL;
    int constructor = 0;
    if (input->kind == CALL) {
        if (input->left && (input->left->kind != VARIABLE || input->left->specialization ||
                            input->left->type_arguments || find_local(input->left->token.text)))
            return 0;
        signature = constructor_signature(input);
        constructor = signature != NULL;
        if (!signature && !find_function_call(input))
            signature = generic_signature(input->token);
    } else if (input->kind == METHOD && generic_method_named(input->token.text)) {
        method = lookup_result_method(input);
        if (method && method->generic_template)
            signature = generic_method_signature(method);
    }
    if (!signature)
        return 0;
    if (!method)
        require_visible(input->token, signature->function.exported);
    Inference inner = {0};
    TypeArgument *arguments = infer_arguments(input, signature, INVALID, NULL, 0, outer ? &inner : NULL);
    if (!arguments) {
        if (outer)
            project_result(target, outer, signature->result_pattern, &inner, call);
        return 1;
    }
    if (constructor)
        finish_constructor(input, arguments);
    else
        finish_specialization(input, method, arguments);
    return 0;
}

Type inference_hint(Expression *input) {
    Inference probe = {0};
    return deferred_input(input, NULL, &probe, input) ? INVALID : hint(input);
}

static int missing_pattern(TypePattern *pattern, TypeArgument *arguments) {
    if (!pattern)
        return 0;
    if (pattern->parameter && !arguments[pattern->parameter - 1].type)
        return 1;
    for (TypePattern *child = pattern->arguments; child; child = child->next)
        if (missing_pattern(child, arguments))
            return 1;
    return 0;
}

static TypeArgument *infer_arguments(Expression *call, GenericSignature *signature,
                                     Type expected, Class *expected_class, int required, Inference *probe) {
    unsigned count = parameter_count(&signature->function);
    CallArgument *bound = bind_call_arguments(call->arguments, &signature->function, count);
    TypeArgument *arguments = allocate(signature->type_count * sizeof(*arguments));
    Inference state = {arguments, allocate(signature->type_count * sizeof(Type))};
    if (probe)
        *probe = state;
    const TypeView **views = allocate(count * sizeof(*views));
    unsigned char *pending = allocate(count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *parameter = bound[i].parameter;
        Expression *input = bound[i].input;
        if (!parameter->type_pattern || (!parameter->type_pattern->parameter &&
                                         !parameter->type_pattern->arguments))
            continue;
        Type literal = parameter->type_parameter && parameter->type != WEAK ? numeric_default(input) : INVALID;
        if (literal) {
            suggest_literal(&state.literals[parameter->type_parameter - 1], literal);
            continue;
        }
        if (deferred_input(input, parameter->type_pattern, &state, call))
            pending[i] = 1;
        else
            infer_input(parameter, input, &state, call, &views[i]);
    }
    int missing = 0;
    for (unsigned index = 0; index < signature->type_count; index++)
        if (!arguments[index].type)
            missing = 1;
    TypePattern *result = signature->result_pattern;
    TypeArgument *parts;
    if (missing && result && result->arguments && signature->function.type != WEAK &&
        expected != VOID && expected != INVALID && matches_generic(result, expected, NULL, &parts))
        infer_pattern(result, expected, NULL, arguments, call);
    if (expected_class && signature->function.type == WEAK) {
        if (missing && result && result->arguments)
            infer_pattern(result, OBJECT, expected_class, arguments, call);
        if (signature->result_parameter &&
            !arguments[signature->result_parameter - 1].type)
            merge_inferred_class(&arguments[signature->result_parameter - 1],
                                 expected_class, call);
    } else if (signature->result_parameter && signature->function.type != WEAK &&
               expected != VOID && expected != INVALID) {
        Type *slot = &arguments[signature->result_parameter - 1].type;
        if (!*slot)
            *slot = (signature->numeric_result_parameter || (result && result->nullable)) ?
                    base_value_type(expected) : expected;
    }
    /* A uniquely determined interface argument outranks a literal default. */
    int resolved = resolve_views(views, bound, count, arguments, signature->type_count, call, 0);
    if (!probe) {
        for (unsigned i = 0; i < signature->type_count; ++i)
            if (!arguments[i].type)
                arguments[i].type = state.literals[i];
        for (unsigned i = 0; i < count; ++i)
            if (pending[i] && missing_pattern(bound[i].parameter->type_pattern, arguments) &&
                !deferred_input(bound[i].input, NULL, NULL, call)) {
                infer_input(bound[i].parameter, bound[i].input, &state, call, &views[i]);
                if (views[i])
                    resolved = 0;
            }
    }
    if (!resolved && !resolve_views(views, bound, count, arguments, signature->type_count, call, required))
        return NULL;
    if (!complete_tuple(arguments, signature->type_count)) {
        if (!required)
            return NULL;
        report_invalid_generic_arguments(call);
        locate(call->token);
        fail("cannot infer type arguments for '%s'; supply them explicitly", call->token.text);
    }
    return arguments;
}

/* Explicit specializations and ordinary arity matches take precedence
   over contextual inference, including when the destination is weak. */
Function *resolve_call_target(Expression *call, Function *method, Type expected,
                              Class *expected_class, int required) {
    if (method) {
        if (!method->generic_template)
            return method;
        if (call->specialization)
            return resolved_specialization(call, method);
    } else {
        Function *target = find_function_call(call);
        if (target)
            return target;
    }
    GenericSignature *signature = method ? generic_method_signature(method) : generic_signature(call->token);
    if (!signature)
        return NULL;
    locate(call->token);
    if (!method)
        require_visible(call->token, signature->function.exported);
    if (method && call->type_arguments)
        return finish_specialization(call, method, call->type_arguments);
    TypeArgument *arguments = infer_arguments(call, signature, expected_class ? WEAK : expected, expected_class, required, NULL);
    return arguments ? finish_specialization(call, method, arguments) : NULL;
}
