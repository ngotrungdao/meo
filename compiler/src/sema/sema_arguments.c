#include "sema_discovery.h"

/* Check the argument itself. An optional field read still names an owned
   slot. A weak result, cast or index observation has no owner to pass. */
static void require_explicit_reference(Expression *arg) {
    if (arg->kind == SWITCH_EXPRESSION) {
        for (SwitchArm *arm = arg->switch_arms; arm; arm = arm->next)
            require_explicit_reference(arm->result);
        return;
    }
    if (arg->kind == BINARY && equal(arg->token.text, "??")) {
        require_explicit_reference(arg->left);
        require_explicit_reference(arg->right);
        return;
    }
    if (arg->kind != VARIABLE && arg->kind != FIELD) return;
    /* Preserve the early, named diagnostic. Resolved result capabilities
       below are authoritative for composed expressions and borrowed slots. */
    const char *name = arg->token.text;
    if (*name == '_') ++name;
    if ((name[0] != 's' && name[0] != 'e') || name[1] != '_') return;
    Binding *source = arg->kind == VARIABLE ? find_local(arg->token.text) : lookup_binding(arg);
    unsigned role = binding_ownership(source);
    if (role & EXPR_EMBEDDED) {
        locate(arg->token);
        fail("embedded argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
    if (role & EXPR_STRONG) {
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

void require_native_array(Binding *p, Expression *input) {
    Type element = native_array_element(p->type);
    if (!element && !p->native_struct_array && !p->native_string_depth) return;
    locate(input->token);
    if (p->native_nullable && is_null_literal(input)) return;
    Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
    if (element == TYPE_UINT8 && local && local->type == OBJECT &&
        local->runtime_type == RT_NATIVE_BUFFER) return;
    Type stored = element >= C_INT && element <= C_UINTMAX_T ?
        (native_unsigned_integer_type(element) ? TYPE_UINT64 : INTEGER) : element;
    int tag = p->native_struct_array ? value_list_type(p->type) : value_list_type(stored);
    if (p->native_string_depth) {
        int actual = local ? local->list_type : LIST_NONE;
        for (int d = p->native_string_depth; d > 1; --d)
            actual = nested_list(actual) && !weak_list(actual) ? nested_list_child(actual) : LIST_NONE;
        if (!local || local->type != OBJECT || actual != value_list_type(TEXT))
            fail("C string array requires a strong local with matching embedded List<string> dimensions");
        return;
    }
    if (!local || local->type != OBJECT || local->list_type != tag) {
        if (element == TYPE_UINT8)
            fail("C uint8 array argument requires a strong NativeBuffer local or strong List<uint8> local");
        fail("C %s array argument requires a strong List<%s> local",
             type_name(p->native_struct_array ? p->type : element),
             type_name(p->native_struct_array ? p->type : stored));
    }
}

/* Normalize an owning field's contract without evaluating its receiver or
   manufacturing C storage. Lowering stages that field separately. */
static Binding *native_source(Expression *input) {
    if (input->kind == VARIABLE) return find_local(input->token.text);
    if (input->kind != FIELD) return NULL;
    Binding *field = resolve_field(input);
    if (!field->native_resource_contract.text) return NULL;
    require_resource_field(input);
    Binding *source = allocate(sizeof(*source));
    *source = *field;
    source->type = OBJECT;
    return source;
}

/* Matching extern declarations in different modules denote one C symbol. */
static int native_releases(Function *function, Binding *source) {
    return source && source->native_resource_release &&
           equal(native_symbol(function), native_symbol(source->native_resource_release));
}

CallArgument *plan_native_arguments(Expression *args, Function *target, unsigned count) {
    CallArgument *bound = bind_native_arguments(args, target, count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *p = bound[i].parameter;
        Expression *input = bound[i].input;
        locate(input->token);
        Expression *place = input->kind == TRANSFER ? input->left : input;
        Binding *source = bound[i].native_source = place->kind == VARIABLE ? find_local(place->token.text) :
            (p->native_pointer || p->resource_mode || p->type == NATIVE_RESOURCE_ARG) ? native_source(place) : NULL;
        if (p->resource_mode) {
            bound[i].native_source = resource_argument_binding(bound, i);
            continue;
        }
        require_native_array(p, input);
        Type array_element = bound[i].native_element = native_array_element(p->type);
        if (array_element && input->kind == VARIABLE) {
            Binding *local = find_local(input->token.text);
            for (unsigned j = 0; j < i; ++j) {
                Expression *other = bound[j].input;
                Type prior = native_array_element(bound[j].parameter->type);
                if (prior && prior != array_element && other->kind == VARIABLE &&
                    find_local(other->token.text) == local)
                    fail("C array arguments borrowing the same list require identical native element types");
            }
        }
        if (p->native_take_policy) {
            if (source) require_transferable_field(source);
            require_resource_transfer(source, "transfer requires a strong NativeResource local");
            if (source->native_resource_pointee != p->type ||
                source->native_resource_const != (p->native_pointer == 1))
                fail("transfer requires identical native pointee type and constness");
            continue;
        }
        if (input->kind == TRANSFER)
            fail("transfer is only supported for a native transfer parameter");
        if (p->native_owned_out) {
            if (resource_borrowed(source)) fail("cannot replace a weak resource parameter");
            if (!resource_owner(source)) fail("owned output requires a strong NativeResource local");
            if (native_releases(target, source))
                fail("NativeResource release function cannot acquire its owned resource");
            if (source->native_resource_pointee != p->type ||
                source->native_resource_const != (p->native_erased_pointer == 2))
                fail("owned output requires identical native pointee type and constness");
            continue;
        }
        if (p->native_nullable && is_null_literal(input)) continue;
        if (p->native_erased_pointer && p->native_pointer) {
            Type expected = p->native_erased_pointer == 2 ? NATIVE_CONST_PTR : NATIVE_PTR;
            if (!source || source->exception_value ||
                (source->type != expected && !(p->native_pointer == 1 &&
                 expected == NATIVE_CONST_PTR && source->type == NATIVE_PTR)))
                fail("C pointer-to-pointer argument requires a matching NativePtr or NativeConstPtr local");
            for (unsigned j = 0; j < i; ++j) {
                Binding *prior = bound[j].parameter;
                if (bound[j].native_source == source && prior->native_pointer &&
                    (!prior->native_erased_pointer || prior->type != p->type ||
                     prior->native_erased_pointer != p->native_erased_pointer))
                    fail("C pointer-to-pointer aliases require identical native pointee types and constness");
            }
            continue;
        }
        if (p->type == NATIVE_RESOURCE_ARG) {
            if (!resource_accessible(source))
                fail("nativeresource argument requires a strong NativeResource local");
            if (source->native_resource_const)
                fail("const NativeResource cannot be passed as mutable nativeresource");
            if (native_releases(target, source))
                fail("NativeResource release function cannot borrow its owned resource");
            continue;
        }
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
            if (resource_accessible(source)) {
                if (native_releases(target, source))
                    fail("NativeResource release function cannot borrow its owned resource");
                if (source->native_resource_pointee != p->type)
                    fail("NativeResource C pointer argument requires an identical native pointee type");
                if (source->native_resource_const && p->native_pointer == 2)
                    fail("const NativeResource cannot be passed to mutable C pointer");
            } else {
                bound[i].native_nullable = validate_native_local(p, source, input->token);
                for (unsigned j = 0; j < i; ++j)
                    if (bound[j].native_source == source && bound[j].parameter->native_pointer &&
                        bound[j].parameter->type != p->type)
                        fail("C pointer arguments borrowing the same local require identical native pointee types");
            }
        }
    }
    return bound;
}

static void discover_native_arguments(Expression *args, Function *target) {
    unsigned count = parameter_count(target);
    CallArgument *bound = plan_native_arguments(args, target, count);
    for (unsigned i = 0; i < count; ++i) {
        Binding *p = bound[i].parameter;
        Expression *input = bound[i].input;
        /* Only ordinary scalar inputs have a Meo value expectation.
           Pointer slots, scoped borrows and callbacks use native adapters. */
        Type expected = INVALID;
        if (p->native_erased_pointer && !p->native_pointer) {
            expected = p->native_erased_pointer == 2 && hint(input) != NATIVE_PTR ? NATIVE_CONST_PTR : NATIVE_PTR;
        } else if (!p->native_pointer && !p->native_struct_array && !p->native_string_depth &&
                   !native_array_element(p->type)) {
            if (p->type == CSTRING) expected = TEXT;
            else if (is_primitive_scalar(p->type) || p->type == TEXT || is_native_pointer(p->type) ||
                     (struct_for_type(p->type) && struct_for_type(p->type)->native_struct))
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
        bound[i].input->readonly_argument = p->type == WEAK && bound[i].input->kind == VARIABLE &&
                                            sema_reads_only(target);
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
            require_argument_ownership(bound[i].input);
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
        if (callable) require_argument_ownership(arg);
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
        discover_value(arg, INTEGER, NULL);
        arg = arg->next;
    }
    if (arg) fail("too many arguments for %s", op->name);
    s->ready_factory = op;
    e->ready_initializer = op;
    return op;
}

static int discover_runtime_call(Expression *e) {
    Binding *receiver = lookup_binding(e->left);
    if (!receiver || !receiver->runtime_type) return 0;
    BuiltinMethod method = resolve_builtin_method(e, receiver);
    if (e->ready_initializer && e->ready_initializer == method.ready) return 1;
    if (receiver->runtime_type == RT_NATIVE_BUFFER && equal(e->token.text, "runAsync")) {
        BufferWorkerCall worker = resolve_buffer_worker(e, receiver);
        discover(e->arguments, INVALID, NULL);
        for (Expression *a = e->arguments->next; a != worker.timeout; a = a->next)
            discover(a, INVALID, NULL);
        discover_value(worker.timeout, INTEGER, NULL);
    } else if (receiver->runtime_type == RT_NATIVE_RESOURCE && equal(e->token.text, "waitReady")) {
        resolve_resource_wait(e, receiver, e->left->kind == FIELD);
        discover(e->arguments, INVALID, NULL);
        discover_value(e->arguments->next, INTEGER, NULL);
    } else if (method.ready && method.operation == RUNTIME_WAIT) {
        discover(e->arguments, INVALID, NULL);
        for (Expression *a = e->arguments->next; a; a = a->next)
            discover_value(a, INTEGER, NULL);
    } else {
        unsigned index = 0;
        for (Expression *a = e->arguments; a; a = a->next)
            discover_value(a, method.arguments[index++], NULL);
    }
    return 1;
}

int builtin_arguments(Expression *e) {
    if (discover_runtime_call(e)) return 1;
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
                discover_value(a, op == NATIVE_BUFFER_WRITE && a == e->arguments ? TEXT : INTEGER, NULL);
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
    require_callback_constructor(s);
    Expression *first = s->value->arguments;
    Expression *second = first ? first->next : NULL;
    Expression *third = second ? second->next : NULL;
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
