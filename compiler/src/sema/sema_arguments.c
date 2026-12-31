#include "sema_discovery.h"

/* Check the argument itself. An optional field read still names an owned
   slot. A weak result, cast or index observation has no owner to pass. */
static void require_explicit_reference(Expression *arg) {
    if (arg->kind != VARIABLE && arg->kind != FIELD) return;
    const char *name = arg->token.text;
    if (*name == '_') ++name;
    if ((name[0] != 's' && name[0] != 'e') || name[1] != '_') return;
    Binding *source = arg->kind == VARIABLE ? find_local(arg->token.text) : lookup_binding(arg);
    if (source && source->type == EMBEDDED) {
        locate(arg->token);
        fail("embedded argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
    if (source && (source->type == OBJECT || source->closure_owner)) {
        locate(arg->token);
        if (source->runtime_type == RT_NATIVE_RESOURCE)
            fail("strong argument '%s' cannot cross a Meo call boundary; NativeResource does not support local weak aliases",
                 arg->token.text);
        fail("strong argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
}

void require_meo_arguments(Expression *args) {
    for (Expression *a = args; a; a = a->next)
        require_explicit_reference(a);
}

/* Native adapters validate their own slots. The effect graph only needs
   parameter bindings for Meo bodies, including constructors and indexers. */
CallArgument *bind_effect_arguments(Expression *args, Function *target) {
    if (target->external) return NULL;
    return bind_call_arguments(args, target, parameter_count(target));
}

static void discover_native_arguments(Expression *args, Function *target) {
    unsigned count = parameter_count(target);
    CallArgument *bound = bind_native_arguments(args, target, count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *p = bound[i].parameter;
        Expression *input = bound[i].input;
        if (p->type == NATIVE_BUFFER_ARG || p->type == NATIVE_CONST_BUFFER_ARG ||
            p->type == NATIVE_BYTE_ARRAY_ARG || p->type == NATIVE_CONST_BYTE_ARRAY_ARG) {
            locate(input->token);
            buffer_argument_binding(bound, i);
        }
        /* A scalar or layout pointer borrows actual local storage. Only
           resource fields have a separate handle-borrowing contract. */
        if (p->native_pointer && !p->native_struct_array && !p->native_erased_pointer &&
            !p->native_string_depth && !p->native_take_policy && !p->native_owned_out &&
            !native_array_element(p->type) && !(p->native_nullable && is_null_literal(input))) {
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            int handle_field = input->kind == FIELD && resolve_field(input)->native_resource_contract.text;
            if (!handle_field && !resource_accessible(local))
                validate_native_local(p, local, input->token);
        }
        /* Only ordinary scalar inputs have a Meo value expectation.
           Pointer slots, scoped borrows and callbacks use native adapters. */
        Type expected = INVALID;
        if (!p->native_pointer && !p->native_erased_pointer && !p->native_struct_array) {
            if (is_primitive_scalar(p->type))
                expected = p->type;
            else if (p->type >= C_INT && p->type <= C_UINTMAX_T) {
                expected = INTEGER;
                if (native_unsigned_integer_type(p->type)) {
                    Type inferred = hint(input);
                    if (inferred != INTEGER && (inferred || input->kind != NEGATE))
                        expected = TYPE_UINT64;
                }
            }
        }
        discover_value(input, expected, NULL);
    }
}

static void discover_meo_arguments(Expression *args, Function *target) {
    unsigned count = parameter_count(target);
    CallArgument *bound = bind_call_arguments(args, target, count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *p = bound[i].parameter;
        if (meo_context->effect_discovery && p->type == WEAK)
            expose_weak_source(bound[i].input, target);
        if (p->type == OBJECT && p->runtime_type == RT_NATIVE_BUFFER) {
            locate(bound[i].input->token);
            buffer_argument_binding(bound, i);
        }
        if (p->resource_mode) {
            /* Transferred fields and call results acquire their final
               binding during lowering. Check known owners here too. */
            Expression *input = bound[i].input;
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!resource_accessible(local) || local->native_resource_release)
                resource_argument_binding(bound, i);
        } else {
            discover_value(bound[i].input, p->type, p->class_type);
            if (p->type == WEAK && !p->list_type)
                check_weak_input(bound[i].input, p->class_type);
            if (p->type == WEAK && p->list_type)
                collection_reference(bound[i].input, p->class_type, p->list_type, "collection argument");
        }
    }
}

void discover_arguments(Expression *args, Function *target, StructType *callable) {
    if ((target && !target->external) || callable)
        require_meo_arguments(args);
    if (target && reply_provider(target)) {
        discover_reply(args, target);
        return;
    }
    if (target && target->scoped_borrow) {
        for (Binding *p = target->parameters; p; p = p->next)
            if (p->runtime_type == RT_NATIVE_VIEW)
                fail("borrowed view requires c_reply dispatch");
    }
    if (target && target->external) {
        discover_native_arguments(args, target);
        return;
    }
    if (target && !target->external) {
        discover_meo_arguments(args, target);
        return;
    }
    CallableParameter *parameter = callable ? callable->callable_parameters : NULL;
    for (Expression *arg = args; arg; arg = arg->next) {
        if (callable) require_callable_slot(callable, parameter, arg);
        discover_value(arg, parameter ? parameter->type : INVALID, parameter ? parameter->class_type : NULL);
        if (parameter && parameter->type == WEAK)
            check_weak_input(arg, parameter->class_type);
        if (parameter)
            parameter = parameter->next;
    }
    if (callable) require_callable_slot(callable, parameter, NULL);
}

/* Direct factories have provider signatures rather than Function entries.
   Receiver factories consume the parent as their only required input.
   Preserve ordinary method discovery for their receiver and effects. */
ReadyOp *discover_ready_factory(Statement *s) {
    Expression *e = s->value;
    locate(e->token);
    require_positional_arguments(e);
    if (e->weak_access || e->type_arguments ||
        (e->kind == CALL && e->left && (e->left->kind != VARIABLE || e->left->type_arguments ||
                                        find_local(e->left->token.text))))
        fail("%s requires a direct initializer", s->class_name.text);
    Binding *source = e->kind == METHOD && e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
    ReadyOp *op = source && source->type == OBJECT && ready_owner(source->runtime_type) ?
        ready_operation(NULL, source->runtime_type, e->token.text) :
        e->kind == CALL ? ready_operation(token_module(e->token), RT_NONE, e->token.text) : NULL;
    if (!op || op->creates != s->runtime_type)
        fail("%s requires a direct factory initializer", s->class_name.text);
    Expression *arg = e->arguments;
    ReadyParameter *param = op->parameters;
    unsigned count = source ? 0 : op->typed ? op->arity : 2;
    for (unsigned i = 0; i < count; ++i) {
        if (!arg) fail("%s expects %u factory arguments", op->name, count);
        Type expected = param ? param->type : (i == 0 ? TEXT : INTEGER);
        discover_value(arg, expected, NULL);
        if (param) param = param->next;
        arg = arg->next;
    }
    if (arg && ready_waits(op)) {
        if (!source) discover_value(arg, INTEGER, NULL);
        arg = arg->next;
    }
    if (arg) fail("too many arguments for %s", op->name);
    s->ready_factory = op;
    return op;
}

int builtin_arguments(Expression *e) {
    Type receiver_type = hint(e->left);
    if (primitive_method_result(e, receiver_type)) {
        require_conversion_syntax(e);
        return 1;
    }
    if (is_native_pointer(receiver_type) &&
        (equal(e->token.text, "copyToBuffer") || equal(e->token.text, "copyFromBuffer"))) {
        locate(e->token);
        Expression *args[5];
        require_pointer_copy(e, receiver_type, args);
        for (unsigned i = 1; i < 5; ++i)
            discover_value(args[i], INTEGER, NULL);
        return 1;
    }
    if (native_conversion_name(e->token.text)) {
        Binding *binding = (e->left->kind == VARIABLE || e->left->kind == FIELD)
                         ? lookup_binding(e->left) : NULL;
        NativeConversion op = resolve_native_conversion(e, binding ? binding->runtime_type : RT_NONE,
                                                        receiver_type);
        if (op) {
            if (op == NATIVE_BOUNDED_COPY) {
                locate(e->token);
                require_bounded_copy(e, binding && binding->runtime_type == RT_NATIVE_RESOURCE ?
                                     "NativeResource" : type_name(receiver_type));
            }
            for (Expression *a = e->arguments; a; a = a->next)
                discover(a, op == NATIVE_BUFFER_WRITE && a == e->arguments ? TEXT : INTEGER, NULL);
            return 1;
        }
    }
    if (receiver_type == TEXT || (is_primitive_scalar(receiver_type) && equal(e->token.text, "toString"))) {
        Function *target = resolve_default_call(e, receiver_type)->declaration;
        Binding *parameter = target ? target->parameters->next : NULL;
        for (Expression *a = e->arguments; a; a = a->next, parameter = parameter->next)
            discover_value(a, parameter->type, NULL);
        return 1;
    }
    /* Literals keep an open numeric width during inference. Once no
       conversion matches, use their concrete default for diagnostics. */
    if (!receiver_type && (e->left->kind == LITERAL || numeric_default(e->left)))
        receiver_type = expression_value_type(e->left);
    if (is_primitive_scalar(receiver_type)) {
        locate(e->token);
        fail("%s has no method '%s'", type_name(receiver_type), e->token.text);
    }
    return discover_collection_call(e);
}

static Function *callback_function(Expression *argument, unsigned arity) {
    if (argument->kind != VARIABLE || argument->type_arguments || argument->token.generic_type ||
        find_local(argument->token.text))
        return NULL;
    Function *function = find_function_with_arity(argument->token, arity);
    if (function)
        require_visible(argument->token, function->exported);
    return function;
}

CallbackTargets checked_callback_targets(Statement *s) {
    Expression *first = s->value->arguments;
    Expression *second = first ? first->next : NULL;
    Expression *third = second ? second->next : NULL;
    if (!s->value->unsafe_context)
        fail("NativeCallback construction requires an unsafe block");
    if (s->runtime_constructor != RT_NATIVE_CALLBACK || !third || third->next ||
        first->argument_label || second->argument_label || third->argument_label)
        fail("NativeCallback constructor expects start, stop and handler functions");
    Function *start = callback_function(first, 3);
    Function *stop = callback_function(second, 1);
    Function *handler = callback_function(third, 1);
    if (!start || !callback_start(start))
        fail("NativeCallback requires an external start function with signature "
             "NativePtr (c_callback_int64, NativePtr, c_callback_done)");
    if (!stop || !stop->external || stop->external_result != VOID || stop->parameters->type != NATIVE_PTR)
        fail("NativeCallback requires an external stop function with signature void (NativePtr)");
    Function *closure = third->callable_target;
    if (closure && !closure->closure_signature) closure = NULL;
    if (!closure && (!handler || handler->external || handler->generic_template || handler->closure_invoke ||
        handler->owner || handler->struct_owner || handler->type != VOID ||
        handler->parameters->type != INTEGER || handler->parameters->named_parameter))
        fail("NativeCallback requires a named non-generic Meo handler with signature void (int64)");
    return (CallbackTargets){start, stop, handler, closure};
}
