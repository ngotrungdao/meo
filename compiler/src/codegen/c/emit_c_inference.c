#include "emit_c_inference.h"
#include "emit_c_callable.h"
#include "emit_c_values.h"

static int numeric_literal(Expression *input) {
    if (input->kind == NEGATE)
        input = input->left;
    return input->kind == LITERAL && input->token.kind == NUMBER;
}

static Type inference_argument_type(Expression *input, Type expected) {
    if (emit_c_is_null(input))
        return INVALID;
    if (input->kind == METHOD && hint(input) == INVALID)
        return INVALID;
    if (input->kind == CALL && !find_struct(input->token) &&
        !find_function_call(input) && generic_signature(input->token) &&
        !infer_generic_call(input, expected, 0))
        return INVALID;
    return emit_c_probe_value_type(input, expected);
}

static void merge_inferred_type(Type *slot, Type type, Expression *call) {
    if (type == INVALID)
        return;
    locate(call->token);
    if ((type < INTEGER && !has_nullable_storage(type)) ||
        (type > NULL_CHAR4 && !struct_for_type(type)))
        fail("generic type arguments must be value types");
    if (*slot && *slot != type)
        fail("conflicting inferred types %s and %s for '%s'",
             type_name(*slot), type_name(type), call->token.text);
    *slot = type;
}

static void merge_inferred_class(TypeArgument *slot, Class *type, Expression *call) {
    if (!type || type->interface_type)
        fail("weak generic parameter requires a class reference");
    if (slot->type && (slot->type != OBJECT || slot->class_type != type)) {
        locate(call->token);
        fail("conflicting inferred class types %s and %s for '%s'",
             slot->class_type ? slot->class_type->name.text : type_name(slot->type),
             type->name.text, call->token.text);
    }
    slot->type = OBJECT;
    slot->class_type = type;
}

static void infer_collection_element(TypePattern *pattern, Type type, Class *referent,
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
    Token name = {0};
    TypeArgument *actual = NULL;
    if (!generic_type_parts(type, referent, &name, &actual) ||
        !equal(name.text, pattern->name.text) || token_module(name) != token_module(pattern->name))
        fail("generic collection argument has incompatible element type");
    TypePattern *child = pattern->arguments;
    while (child && actual) {
        infer_collection_element(child, actual->type, actual->class_type, arguments, call);
        child = child->next;
        actual = actual->next;
    }
    if (child || actual)
        fail("generic collection argument has incompatible element type");
}

static void infer_collection_shape(TypePattern *pattern, int tag, Class *leaf,
                                   TypeArgument *arguments, Expression *call) {
    if (!pattern || !pattern->arguments)
        return;
    int list = equal(pattern->name.text, "List");
    int map = equal(pattern->name.text, "Map");
    int set = equal(pattern->name.text, "Set");
    if (!list && !map && !set)
        return;
    if (list) {
        if (nested_list(tag)) {
            if (pattern->arguments->ownership != (weak_list(tag) ? WEAK : EMBEDDED))
                fail("generic collection argument has incompatible element type");
            infer_collection_shape(pattern->arguments, nested_list_child(tag), leaf, arguments, call);
            return;
        }
        Type type = tag == LIST_WEAK ? WEAK : tag == LIST_EMBED ? EMBEDDED :
                    tag >= LIST_VALUE_BASE ? list_element_type(tag) : INVALID;
        if (!type)
            fail("generic collection argument requires a list");
        infer_collection_element(pattern->arguments, type, leaf, arguments, call);
        return;
    }
    if (tag >= 0)
        fail("generic collection argument requires a %s", set ? "set" : "map");
    MapType *actual = map_type(tag);
    if (!actual || (actual->value == VOID) != set)
        fail("generic collection argument requires a %s", set ? "set" : "map");
    if (actual->key_collection)
        infer_collection_shape(pattern->arguments, actual->key_collection, actual->key_referent, arguments, call);
    else
        infer_collection_element(pattern->arguments, actual->key, actual->key_referent, arguments, call);
    if (map && actual->value_collection)
        infer_collection_shape(pattern->arguments->next, actual->value_collection, actual->referent, arguments, call);
    else if (map)
        infer_collection_element(pattern->arguments->next, actual->value, actual->referent, arguments, call);
}

static void infer_collection_argument(TypePattern *pattern, Expression *input,
                                      TypeArgument *arguments, Expression *call) {
    if (!pattern || !pattern->arguments || emit_c_is_null(input) ||
        (!equal(pattern->name.text, "List") && !equal(pattern->name.text, "Map") && !equal(pattern->name.text, "Set")))
        return;
    Binding *source = object_binding(input);
    infer_collection_shape(pattern, source->list_type, source->class_type, arguments, call);
}

Function *emit_c_specialize_bound_method(Expression *expression, Function *method,
                                         StructType *callable) {
    GenericSignature *signature = generic_method_signature(method);
    TypeArgument *arguments = allocate(signature->type_count * sizeof(*arguments));
    Binding *parameter = signature->function.parameters;
    CallableParameter *actual = callable->callable_parameters;
    for (; parameter && actual; parameter = parameter->next, actual = actual->next) {
        if (parameter->type_pattern && parameter->type_pattern->arguments)
            infer_collection_element(parameter->type_pattern, actual->type,
                                     actual->class_type, arguments, expression);
        if (parameter->type_parameter) {
            TypeArgument *slot = &arguments[parameter->type_parameter - 1];
            if (parameter->type == WEAK) {
                if (actual->type != WEAK)
                    fail("method '%s' does not match callable '%s'",
                         expression->token.text, callable->name.text);
                merge_inferred_class(slot, actual->class_type, expression);
            } else {
                Type type = actual->type;
                if (has_nullable_storage(parameter->type))
                    type = base_value_type(type);
                merge_inferred_type(&slot->type, type, expression);
            }
        }
    }
    if (signature->result_pattern && signature->result_pattern->arguments)
        infer_collection_element(signature->result_pattern,
                                 callable->callable_result == WEAK ? OBJECT : callable->callable_result,
                                 callable->callable_result_class, arguments, expression);
    if (signature->result_parameter && signature->function.type == WEAK) {
        if (callable->callable_result != WEAK)
            fail("method '%s' does not match callable '%s'",
                 expression->token.text, callable->name.text);
        merge_inferred_class(&arguments[signature->result_parameter - 1],
                             callable->callable_result_class, expression);
    } else if (signature->result_parameter) {
        Type result = callable->callable_result;
        if (has_nullable_storage(signature->function.type))
            result = base_value_type(result);
        merge_inferred_type(&arguments[signature->result_parameter - 1].type,
                            result, expression);
    }
    for (unsigned index = 0; index < signature->type_count; index++) {
        if (!arguments[index].type)
            fail("cannot infer type arguments for method '%s' from callable '%s'",
                 expression->token.text, callable->name.text);
        if (index + 1 < signature->type_count)
            arguments[index].next = &arguments[index + 1];
    }
    Function *specialization = specialize_method_call(expression, method, arguments);
    specialize_functions();
    validate_late_generic_structs();
    validate_specialization_types();
    validate_late_generic_classes();
    return specialization;
}

static Function *infer_generic(Expression *call, Function *method, Type expected,
                               Class *expected_class, int required) {
    if (call->specialization)
        return call->specialization;
    if (!method && call->left && call->left->specialization)
        return call->specialization = call->left->specialization;
    GenericSignature *signature = method ? generic_method_signature(method) : generic_signature(call->token);
    if (!signature)
        return NULL;
    locate(call->token);
    if (!method)
        require_visible(call->token, signature->function.exported);
    if (method && call->type_arguments) {
        Function *function = specialize_method_call(call, method, call->type_arguments);
        specialize_functions();
        validate_late_generic_structs();
        validate_specialization_types();
        validate_late_generic_classes();
        return function;
    }
    unsigned count = parameter_count(&signature->function);
    CallArgument *bound = emit_c_bind_call_arguments(call->arguments, &signature->function, count);
    TypeArgument *arguments = allocate(signature->type_count * sizeof(*arguments));
    /* Collect types from already typed expressions before defaulting literals
       or using a result context to resolve an otherwise unknown parameter. */
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        Expression *input = bound[index].input;
        infer_collection_argument(parameter->type_pattern, input, arguments, call);
        TypePattern *pattern = parameter->type_pattern;
        Binding *bound_receiver = NULL;
        Function *bound_method = input->kind == FIELD ?
                                 resolve_bound_method(input, &bound_receiver) : NULL;
        if (pattern && pattern->arguments && generic_callable_export(pattern->name) >= 0 &&
            !emit_c_is_null(input) && input->kind != LAMBDA && !bound_method &&
            !(input->kind == VARIABLE && !find_local(input->token.text) &&
              find_function(input->token))) {
            Type actual = inference_argument_type(input, INVALID);
            if (actual != INVALID)
                infer_collection_element(pattern, actual, NULL, arguments, call);
        }
        if (!parameter->type_parameter || emit_c_is_null(input))
            continue;
        TypeArgument *slot = &arguments[parameter->type_parameter - 1];
        if (parameter->type == WEAK) {
            locate(input->token);
            Binding *source = object_binding(input);
            if (source->list_type)
                fail("weak generic parameter requires a class reference");
            merge_inferred_class(slot, source->class_type, call);
        } else if (!numeric_literal(input)) {
            Type type = inference_argument_type(input, INVALID);
            if (has_nullable_storage(parameter->type))
                type = base_value_type(type);
            merge_inferred_type(&slot->type, type, call);
        }
    }
    if (expected_class && signature->function.type == WEAK) {
        int missing = 0;
        for (unsigned index = 0; index < signature->type_count; index++)
            if (!arguments[index].type)
                missing = 1;
        if (missing && signature->result_pattern && signature->result_pattern->arguments)
            infer_collection_element(signature->result_pattern, OBJECT, expected_class,
                                     arguments, call);
        if (signature->result_parameter &&
            !arguments[signature->result_parameter - 1].type)
            merge_inferred_class(&arguments[signature->result_parameter - 1],
                                 expected_class, call);
    } else if (signature->result_parameter && signature->function.type != WEAK &&
               expected != VOID && expected != INVALID) {
        Type *slot = &arguments[signature->result_parameter - 1].type;
        if (!*slot)
            *slot = has_nullable_storage(signature->function.type) ? base_value_type(expected) : expected;
    }
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        Expression *input = bound[index].input;
        if (parameter->type_parameter && parameter->type != WEAK &&
            numeric_literal(input) && has_fractional_literal(input)) {
            Type *slot = &arguments[parameter->type_parameter - 1].type;
            if (!*slot)
                *slot = FLOAT;
        }
    }
    for (unsigned index = 0; index < count; index++) {
        Binding *parameter = bound[index].parameter;
        if (parameter->type_parameter && parameter->type != WEAK && numeric_literal(bound[index].input)) {
            Type *slot = &arguments[parameter->type_parameter - 1].type;
            if (!*slot)
                *slot = INTEGER;
        }
    }
    for (unsigned index = 0; index < signature->type_count; index++) {
        if (!arguments[index].type) {
            if (!required)
                return NULL;
            locate(call->token);
            fail("cannot infer type arguments for '%s'; supply them explicitly", call->token.text);
        }
        if (index + 1 < signature->type_count)
            arguments[index].next = &arguments[index + 1];
    }
    Function *function = method ? specialize_method_call(call, method, arguments) :
                                  specialize_call(call, arguments);
    specialize_functions();
    validate_late_generic_structs();
    validate_specialization_types();
    validate_late_generic_classes();
    return function;
}

Function *infer_generic_call(Expression *call, Type expected, int required) {
    return infer_generic(call, NULL, expected, NULL, required);
}

Function *infer_generic_method(Expression *call, Function *method, Type expected, int required) {
    return infer_generic(call, method, expected, NULL, required);
}

Function *infer_generic_weak_call(Expression *call, Class *expected, int required) {
    return infer_generic(call, NULL, WEAK, expected, required);
}

Function *infer_generic_weak_method(Expression *call, Function *method,
                                    Class *expected, int required) {
    return infer_generic(call, method, WEAK, expected, required);
}

