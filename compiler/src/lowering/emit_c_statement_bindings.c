#include "compiler.h"
#include "../codegen/c/emit_c_statement_internal.h"
#include "../codegen/c/emit_c_builtin.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_closure.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

Function *emit_c_resource_contract(EmitCContext *ctx, Function *release) {
    release->external_called = 1;
    emit_c_note_native(ctx, release);
    if ((release->parameters->native_pointer || release->parameters->native_release_nonzero) &&
        !release->native_release_thunk)
        release->native_release_thunk = ++ctx->temporary_id;
    return release;
}

const char *emit_c_resource_callback(Function *release) {
    if (!release->native_release_thunk)
        return emit_c_function_name(release);
    return emit_c_format("meo_native_release_thunk_%d", release->native_release_thunk);
}

/* Register a closed owner before any fallible acquisition. Staging roots
   need only the owner. Named locals also survive exception jumps. */
void emit_c_resource_owner(EmitCContext *ctx, Function *release, const char *owner, const char *local) {
    const char *callback = emit_c_resource_callback(release);
    int status = release->parameters->native_release_nonzero;
    fprintf(ctx->output, "    MeoOwner %s;\n", owner);
    if (local)
        fprintf(ctx->output, "    MeoNativeResource *volatile %s = ", local);
    else
        fputs("    (void)", ctx->output);
    fprintf(ctx->output, "meo_native_resource_new_status(&%s, %s, %s);\n",
            owner, status ? "NULL" : callback, status ? callback : "NULL");
}

Function *emit_c_resource_callee(Expression *call) {
    if (call->kind == CALL) return find_function_call(call);
    if (call->kind != METHOD) return NULL;
    if (call->left->kind == VARIABLE && !find_local(call->left->token.text)) {
        Class *type = find_class(call->left->token);
        if (type) return resolve_static_method(call, type);
    }
    Binding *receiver = object_binding(call->left);
    if (!receiver->class_type || receiver->list_type)
        fail("resource method requires a class receiver");
    return resolve_method(call, receiver);
}

void emit_c_resource_call(EmitCContext *ctx, Expression *call, Function *function,
                          Function *release, const char *owner) {
    if (!function || !function->native_result_release.text ||
        function->external || call->type_arguments)
        fail("NativeResource transfer requires an internal resource-returning function");
    if (emit_c_resource_contract(ctx, function->result_release) != release)
        fail("NativeResource release contracts do not match");
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *receiver = "";
    if (function->owner && !function->static_method) {
        Binding *binding = object_binding(call->left);
        const char *handle = emit_c_lowering_acquire_weak(ctx, call->left, binding->class_type, 0);
        receiver = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
        emit_c_lowering_track_weak(ctx, receiver);
        if (call->weak_access)
            emit_c_guard_weak(ctx, receiver);
    }
    const char *args_scope = call->weak_access ? emit_c_lowering_cleanup_mark(ctx) : NULL;
    const char *arguments = emit_c_lowering_arguments(ctx, call, call->arguments, function, receiver);
    if (call->weak_access)
        fprintf(ctx->output, "    if (meo_weak_target(%s))\n", receiver);
    fprintf(ctx->output, "    %s(&%s%s%s);\n", emit_c_function_name(function), owner,
            *arguments ? ", " : "", arguments);
    if (call->weak_access) {
        emit_c_lowering_cleanup_to(ctx, args_scope);
        fputs("    }\n", ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    flow_invalidate_receiver();
}

const char *emit_c_resource_provider(Binding *field, const char *parent) {
    Binding *provider = field->resource_provider;
    if (!provider) return "NULL";
    return emit_c_format("&((%s *)meo_resource_parent((MeoObject *)%s))->%s",
                         emit_c_symbol("meo_class_", provider->declaring_class->name), parent,
                         emit_c_name("meo_field_", provider->name));
}

void emit_c_require_transferable_field(Binding *field) {
    if (field->resource_provider)
        fail("cannot transfer dependent resource field '%s' out of its owner", field->name);
}

Binding *emit_c_resource_field(EmitCContext *ctx, Expression *expression,
                              const char **parent, const char **slot) {
    if (!expression || expression->kind != FIELD)
        fail("expected an owning NativeResource field");
    Binding *field = resolve_field(expression);
    if (!field->native_resource_contract.text || field->static_member || !field->declaring_class)
        fail("expected an owning NativeResource field");
    Expression *base = expression->left;
    Binding *receiver = object_binding(base);
    if (expression->weak_access) {
        /* Keep the original parent identity through argument evaluation.
           Resolve the weak handle again at every access to its slot. */
        const char *held;
        if (base->kind == VARIABLE && receiver->type == WEAK) {
            held = emit_c_name("meo_v_", receiver->name);
        } else {
            const char *handle = emit_c_lowering_acquire_weak(ctx, base, receiver->class_type, 0);
            held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
            emit_c_lowering_track_weak(ctx, held);
        }
        *parent = emit_c_format("meo_weak_target(%s)", held);
    } else {
        if (base->kind != VARIABLE || receiver->type != OBJECT || !receiver->class_type)
            fail("NativeResource field move requires a strong local class receiver");
        *parent = emit_c_name("meo_v_", receiver->name);
    }
    emit_c_resource_contract(ctx, field->native_resource_release);
    const char *checked = expression->weak_access ? emit_c_format("meo_resource_parent(%s)", *parent) : *parent;
    *slot = emit_c_lowering_field_code(expression, checked);
    return field;
}

Value emit_c_lower_reply(EmitCContext *ctx, Expression *e, Function *provider) {
    unsigned last = parameter_count(provider) - 1;
    CallArgument *bound = bind_native_arguments(e->arguments, provider, last + 1);
    Function *handler = bound[last].input->callable_target;
    if (!handler || handler->reply_state != REPLY_VERIFIED)
        fail("synchronous reply handler has not been verified");
    ctx->features |= USE_REPLY;
    emit_c_note_native(ctx, provider);
    emit_c_reference(ctx, handler);
    const char *mark = emit_c_lowering_cleanup_mark(ctx);
    Binding *reply = bound[last].parameter;
    /* C does not specify evaluation order. Stage values and weak controls
       in source order before opening the ticket, including throwing inputs. */
    const char *inputs = "";
    for (unsigned i = 0; i < last; ++i) {
        Value v = emit_c_value_argument(ctx, bound[i].parameter, bound[i].input);
        inputs = emit_c_format("%s%s, ", inputs, v.code);
    }
    const char *callback = emit_c_function_name(handler);
    if (handler->closure_signature) {
        const char *name = emit_c_name("meo_v_", bound[last].input->token.text);
        callback = emit_c_format("NULL, %s, %s.target", callback, name);
    } else if (reply->reply_inputs) {
        callback = emit_c_format("%s, NULL, NULL", callback);
    }
    Value result = {emit_c_format("meo_reply_invoke%s(%s%s, %s)", emit_c_reply_suffix(reply),
                                 inputs, callback, emit_c_function_name(provider)),
                    provider->type};
    result = emit_c_lowering_temporary(ctx, result);
    emit_c_lowering_cleanup_to(ctx, mark);
    flow_invalidate_receiver();
    return result;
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

static void emit_callback_local(EmitCContext *ctx, Statement *s) {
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
    emit_c_reference(ctx, closure ? closure : handler);
    start->external_called = stop->external_called = 1;
    emit_c_note_native(ctx, start);
    emit_c_note_native(ctx, stop);
    ctx->features |= USE_CALLBACKS;
    const char *owner = emit_c_name("meo_owner_", s->token.text);
    fprintf(ctx->output, "    MeoOwner %s;\n    MeoNativeCallback *%s = meo_callback_new(&%s, %s, %s, %s);\n",
            owner, emit_c_name("meo_v_", s->token.text), owner, emit_c_function_name(start),
            emit_c_function_name(stop), closure ? "NULL" : emit_c_function_name(handler));
    if (closure) {
        const char *slot = emit_c_name("meo_v_", s->token.text);
        const char *source = emit_c_name("meo_v_", third->token.text);
        fprintf(ctx->output, "    if (%s->registration) { %s->invoke = %s; %s->environment = %s.target; }\n",
                slot, slot, emit_c_function_name(closure), slot, source);
    }
    bind_declaration(s, OBJECT, NULL);
    flow_invalidate_receiver();
    meo_context->locals->native_resource_release = stop;
}

/* An owner registered above its argument temporaries must outlive them. */
static void finish_owner(EmitCContext *ctx, const char *boundary, const char *owner, const char *value) {
    fprintf(ctx->output, "    meo_disarm_owner(&%s);\n", owner);
    emit_c_lowering_cleanup_to(ctx, boundary);
    fprintf(ctx->output, "    meo_track_owner(&%s, (MeoObject *)%s);\n", owner, value);
}

/* Local slots are already registered. For an embedded destination, argument
   evaluation may invalidate the receiver or open the field through an alias.
   Recheck both before entering C and acquire directly into that field. */
void emit_c_resource_factory(EmitCContext *ctx, Expression *factory, Function *opener,
                             const char *slot, Binding *field, const char *parent) {
    opener->external_called = 1;
    NativeBorrow *borrows = NULL;
    const char *boundary = field ? emit_c_lowering_cleanup_mark(ctx) : NULL;
    const char *arguments = emit_c_lowering_native_arguments(ctx, NULL, factory->arguments, opener, "", &borrows, parent);
    const char *resource = slot;
    if (field) {
        Function *release = field->native_resource_release;
        const char *callback = emit_c_resource_callback(release);
        int status = release->parameters->native_release_nonzero;
        resource = emit_c_format("meo_factory_field_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    meo_native_resource_prepare_field((MeoObject *)%s, &%s, %s, %s);\n"
                             "    MeoNativeResource *%s = (MeoNativeResource *)%s;\n"
                             "    if (%s->handle) { fputs(\"MEO native resource field is already open\\n\", stderr); meo_cleanup_and_exit(); }\n",
                parent, slot, status ? "NULL" : callback, status ? callback : "NULL",
                resource, slot, resource);
    }
    const char *call = emit_c_commit_native_transfer(ctx, factory->arguments, opener,
        emit_c_format("%s(%s)", emit_c_function_name(opener), arguments));
    const char *result = emit_c_format("meo_native_factory_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    void *%s = (void *)%s;\n", result, call);
    const char *output_error = emit_c_acquire_native_outputs(ctx, factory->arguments, opener, borrows, result);
    const char *result_alias = emit_c_guard_native_factory_result(ctx, factory->arguments, opener, result);
    /* No fallible work between acquiring a distinct handle and owning it. */
    fprintf(ctx->output, "    if (!%s) meo_native_resource_acquire(%s, %s);\n", result_alias, resource, result);
    fprintf(ctx->output, "    if (%s) { fputs(\"MEO native factory result aliases a borrowed NativeResource handle\\n\", stderr); meo_cleanup_and_exit(); }\n", result_alias);
    if (output_error)
        fprintf(ctx->output, "    if (%s) { fputs(\"MEO native owned output aliases an owned handle\\n\", stderr); meo_cleanup_and_exit(); }\n", output_error);
    emit_c_validate_native_borrows(ctx, factory->arguments, opener, borrows);
    if (field) {
        /* Array staging may register cleanup entries inside the guard.
           Retire them before those C locals leave scope. If skipped, the
           enclosing assignment still owns the argument temporaries. */
        emit_c_lowering_cleanup_to(ctx, boundary);
        fputs("    }\n", ctx->output);
    }
}

static void emit_resource_local(EmitCContext *ctx, Statement *s) {
    Expression *factory = s->value->arguments;
    Expression *input = s->runtime_constructor == RT_NATIVE_RESOURCE && factory &&
                        factory->kind == TRANSFER && !factory->next && !factory->argument_label ?
                        factory->left : NULL;
    const char *owner = emit_c_name("meo_owner_", s->token.text);
    const char *resource = emit_c_name("meo_v_", s->token.text);
    Function *closer;
    if (!input) {
        Function *opener;
        closer = resolve_resource_factory(s, &opener);
        emit_c_resource_contract(ctx, closer);
        emit_c_resource_owner(ctx, closer, owner, resource);
        if (opener) {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            emit_c_resource_factory(ctx, factory, opener, resource, NULL, NULL);
            emit_c_lowering_cleanup_to(ctx, boundary);
        }
    } else if (input->kind == FIELD) {
        const char *parent, *slot;
        Binding *field = emit_c_resource_field(ctx, input, &parent, &slot);
        emit_c_require_transferable_field(field);
        closer = field->native_resource_release;
        fprintf(ctx->output, "    (void)meo_native_resource_borrow((MeoNativeResource *)%s);\n", slot);
        emit_c_resource_owner(ctx, closer, owner, resource);
        fprintf(ctx->output, "    meo_native_resource_take_field((MeoObject *)%s, &%s, &%s);\n",
                parent, slot, owner);
    } else if (input->kind == CALL || input->kind == METHOD) {
        Function *function = emit_c_resource_callee(input);
        if (!function || !function->native_result_release.text)
            fail("NativeResource transfer requires an internal resource-returning function");
        closer = emit_c_resource_contract(ctx, function->result_release);
        emit_c_resource_owner(ctx, closer, owner, resource);
        emit_c_resource_call(ctx, input, function, closer, owner);
    } else {
        Binding *source = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
        require_resource_transfer(source, "NativeResource move requires transfer of a strong NativeResource local");
        closer = source->native_resource_release;
        /* Moving ownership also moves the implicit release into this scope. */
        emit_c_note_native(ctx, closer);
        const char *source_owner = emit_c_name("meo_owner_", source->name);
        const char *source_resource = emit_c_name("meo_v_", source->name);
        fprintf(ctx->output, "    (void)meo_native_resource_borrow(%s);\n",
                source_resource);
        fprintf(ctx->output, "    MeoOwner %s;\n"
                "    MeoNativeResource *volatile %s = meo_native_resource_new_status(&%s, %s->release, %s->release_status);\n"
                "    meo_native_resource_move_local(&%s, &%s);\n"
                "    %s = (MeoNativeResource *)%s.object;\n",
                owner, resource, owner, source_resource, source_resource,
                source_owner, owner, source_resource, source_owner);
    }
    if (input)
        fprintf(ctx->output, "    %s = (MeoNativeResource *)%s.object;\n", resource, owner);
    bind_declaration(s, OBJECT, NULL);
    bind_resource_contract(meo_context->locals, closer);
    flow_invalidate_receiver();
}

void emit_c_statement_own(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    if (s->runtime_type == RT_NATIVE_CALLBACK) {
        emit_callback_local(ctx, s);
        return;
    }
    if (ready_owner(s->runtime_type)) {
        emit_c_ready_local(ctx, s);
        return;
    }
    if (s->value->kind == LAMBDA && s->value->lambda->task_body) {
        Class *type = reference_class(s->class_name, s->list_type);
        emit_c_launch_task(ctx, s->value, type, emit_c_name("meo_v_", name));
        bind_declaration(s, OBJECT, type);
        return;
    }
    if (s->runtime_type == RT_NATIVE_VIEW) {
        Expression *source = s->value->arguments;
        Expression *offset = source ? source->next : NULL;
        Expression *count = offset ? offset->next : NULL;
        if (s->runtime_constructor != RT_NATIVE_VIEW || !source || !offset || !count ||
            count->next || source->argument_label || offset->argument_label || count->argument_label)
            fail("NativeView constructor expects a strong buffer/resource local, offset, and count");
        Binding *backing = source->kind == VARIABLE ? find_local(source->token.text) : NULL;
        if (!resource_accessible(backing) &&
            !(backing && backing->type == OBJECT && backing->runtime_type == RT_NATIVE_BUFFER))
            fail("NativeView requires a strong NativeBuffer or NativeResource local");
        int resource = backing->runtime_type == RT_NATIVE_RESOURCE;
        int readonly = resource ? backing->native_resource_const : backing->buffer_mode == BUFFER_READ;
        if (resource && !s->value->unsafe_context)
            fail("NativeView of NativeResource requires an unsafe block and a native extent/lifetime contract");
        Value start = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, offset, INTEGER));
        Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, count, INTEGER));
        const char *owner = emit_c_name("meo_owner_", name);
        fprintf(ctx->output, "    MeoOwner %s;\n"
                "    MeoNativeView *%s = meo_native_view_new(&%s, (MeoObject *)%s, %d, %d, %s, %s);\n",
                owner, emit_c_name("meo_v_", name), owner,
                resource_borrowed(backing) ? backing->native_resource_code : emit_c_name("meo_v_", backing->name),
                resource, readonly, start.code, length.code);
        bind_declaration(s, OBJECT, NULL);
        meo_context->locals->native_resource_const = readonly;
        return;
    }
    StructType *owned_type = struct_for_type(s->type);
    if (owned_type && owned_type->callable_type) {
        if (!s->value || s->value->kind != LAMBDA)
            fail("strong callable local '%s' requires a closure literal", name);
        emit_c_lower_lambda(ctx, s->value, s->type, name, NULL, NULL);
        bind_token(&s->token, s->type);
        meo_context->locals->closure_owner = 1;
        return;
    }
    if (s->runtime_type == RT_NATIVE_RESOURCE) {
        emit_resource_local(ctx, s);
        return;
    }
    Class *class_type = s->runtime_type ? NULL : reference_class(s->class_name, s->list_type);
    const char *type_name;
    const char *owner_name;
    Class *actual = s->runtime_type ? NULL : reference_class(s->constructor, s->list_constructor);
    if (!s->list_type && !s->runtime_type) require_concrete(actual);
    if (s->runtime_constructor != s->runtime_type || s->list_constructor != s->list_type ||
        (!s->runtime_type && (s->list_type ? actual != class_type : !is_subclass(actual, class_type))))
        fail("constructor must match %s '%s'", s->list_type ? "list type" : "class",
             s->runtime_type ? reference_traits(0, s->runtime_type).name :
             emit_c_lowering_reference_type_name(class_type, s->list_type));
    type_name = nested_list(s->list_type) || class_type ? emit_c_child_symbol(class_type, s->list_type) : NULL;
    owner_name = emit_c_name("meo_owner_", name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments;
    const char *instance = emit_c_name("meo_v_", name);
    if (actual != class_type)
        instance = emit_c_format("((%s *)%s)", emit_c_symbol("meo_class_", actual->name), instance);
    Binding *copy_source = NULL;
    int weak_copy = 0;
    if (s->copy_constructor) {
        copy_source = class_copy_source(s, class_type);
        weak_copy = copy_source->type == WEAK;
        arguments = "";
    } else if (class_type && class_type->channel_message) {
        Expression *capacity = s->value->arguments;
        if (!capacity || !capacity->next || capacity->next->next ||
            capacity->argument_label || capacity->next->argument_label)
            fail("Channel<T> requires message and byte limits");
        Value count = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, capacity, INTEGER));
        Value bytes = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, capacity->next, INTEGER));
        arguments = emit_c_format("%s, %s", count.code, bytes.code);
    } else if (s->runtime_type == RT_NATIVE_BUFFER) {
        Expression *size = s->value->arguments;
        if (!size || size->next || size->argument_label)
            fail("NativeBuffer constructor expects one positional size");
        arguments = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, size, INTEGER)).code;
    } else {
        if (!s->list_type && class_type)
            s->value->direct_call = class_constructor(actual, s->value->arguments);
        arguments = emit_c_lowering_constructor_arguments(ctx, actual, s->list_type, s->value->arguments);
    }
    fprintf(ctx->output, "    %sMeoOwner %s;\n", emit_c_internal_local(ctx), owner_name);
    if (weak_copy) {
        const char *value_name = emit_c_name("meo_v_", name);
        const char *target = emit_c_format("meo_copy_target_%u", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = NULL;\n", type_name, value_name);
        fprintf(ctx->output, "    %s *%s = (%s *)meo_weak_target(%s);\n",
                type_name, target, type_name, emit_c_name("meo_v_", copy_source->name));
        fprintf(ctx->output, "    if (%s) {\n", target);
        fprintf(ctx->output, "        %s = meo_new_owner(&%s, &%s_type);\n",
                value_name, owner_name, type_name);
        fprintf(ctx->output, "        %s(%s, %s, %s, %d, 1);\n",
                emit_c_symbol("meo_copy_fields_", class_type->name), value_name, target,
                emit_c_quoted_source_path(s->token.path), s->token.line);
        fputs("    } else {\n", ctx->output);
        Expression *fallback = s->copy_fallback;
        const char *temps = emit_c_lowering_cleanup_mark(ctx);
        arguments = emit_c_lowering_constructor_arguments(ctx, class_type, 0, fallback->arguments);
        fprintf(ctx->output, "        %s = meo_new_owner(&%s, &%s_type);\n",
                value_name, owner_name, type_name);
        emit_c_lowering_class_field_defaults(ctx, class_type, value_name);
        if (class_type->constructor) {
            emit_c_lowering_call_constructor(ctx, class_constructor(class_type, fallback->arguments), value_name, arguments);
            flow_invalidate_receiver();
        }
        /* Fallback argument guards have block lifetime. Unwind them before
           leaving this branch, keeping the new root registered outside. */
        finish_owner(ctx, temps, owner_name, value_name);
        fputs("    }\n", ctx->output);
    } else {
        if (s->runtime_type == RT_NATIVE_BUFFER)
            fprintf(ctx->output, "    MeoNativeBuffer *%s = meo_native_buffer_new(&%s, %s);\n",
                    emit_c_name("meo_v_", name), owner_name, arguments);
        else if (map_or_set_tag(s->list_type))
            fprintf(ctx->output, "    MeoValueMap *%s = meo_map_new_owner(&%s, &meo_map_type_%d);\n",
                    emit_c_name("meo_v_", name), owner_name, -s->list_type);
        else if (stored_list(s->list_type))
            fprintf(ctx->output, "    MeoEmbeddedList *%s = meo_list_new_stored(&%s, %s);\n",
                    emit_c_name("meo_v_", name), owner_name,
                    emit_c_lowering_list_storage_arguments(s->list_type));
        else
            fprintf(ctx->output, "    %s *%s = %s(&%s, &%s_type);\n",
                    s->list_type ? "MeoEmbeddedList" : type_name, emit_c_name("meo_v_", name),
                    s->list_type ? "meo_list_new_owner" : "meo_new_owner", owner_name,
                    actual == class_type ? type_name : emit_c_symbol("meo_class_", actual->name));
        if (copy_source)
            fprintf(ctx->output, "    %s(%s, %s, %s, %d, 1);\n", emit_c_symbol("meo_copy_fields_", class_type->name),
                    emit_c_name("meo_v_", name), emit_c_name("meo_v_", copy_source->name),
                    emit_c_quoted_source_path(s->token.path), s->token.line);
        else if (!s->list_type && class_type)
            emit_c_lowering_class_field_defaults(ctx, actual, instance);
    }
    bind_declaration(s, OBJECT, class_type);
    if (!s->list_type && class_type) {
        s->resource_class = actual;
        meo_context->locals->local_owner = s;
        if (actual == class_type && !actual->constructor && !actual->base)
            s->local_class = class_type;
    }
    if (class_type && class_type->channel_message)
        fprintf(ctx->output, "    meo_channel_init(%s, %s);\n", emit_c_name("meo_v_", name), arguments);
    if (!s->list_type && actual && actual->constructor && !s->copy_constructor) {
        emit_c_lowering_call_constructor(ctx, s->value->direct_call, instance, arguments);
        flow_invalidate_receiver();
    }
    finish_owner(ctx, boundary, owner_name, emit_c_name("meo_v_", name));
    if (s->snapshot_source && snapshot_cursor(class_type)) {
        const char *entry = emit_c_name("meo_iteration_", s->snapshot_source);
        fprintf(ctx->output, "    if (%s.source_state == MEO_SOURCE_ACTIVE) %s.source_state = MEO_SOURCE_SNAPSHOT;\n",
                entry, entry);
    }
}

void emit_c_statement_observe(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    Class *class_type = reference_class(s->class_name, s->list_type);
    const char *slot = emit_c_name("meo_v_", name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *initial = emit_c_lowering_acquire_weak(ctx, s->value, class_type, s->list_type);
    bind_declaration(s, WEAK, class_type);
    fprintf(ctx->output, "    MeoWeakControl *%s = %s;\n", slot, initial);
    emit_c_lowering_cleanup_to(ctx, boundary);
    if (s->iterator_source) {
        const char *entry = emit_c_name("meo_iteration_", name);
        fprintf(ctx->output, "    MeoOwner %s;\n    meo_begin_source_iteration(&%s, &%s);\n", entry, entry, slot);
        if (s->iterator_source == ITERATION_PAIRED)
            fprintf(ctx->output, "    %s.source_state = MEO_SOURCE_PAIRED;\n", entry);
    } else {
        emit_c_lowering_track_weak(ctx, slot);
    }
}

void emit_c_statement_declare(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    const char *slot = emit_c_name("meo_v_", name);
    int owns_storage = emit_c_managed_value(s->type);
    StructType *declared_type = struct_for_type(base_value_type(s->type));
    if (declared_type && declared_type->exception_type)
        fail("exception values can only be bound in a catch clause");
    if (s->value && s->value->kind == LAMBDA &&
        (!declared_type || !declared_type->callable_type))
        fail("closure literal requires a callable type");
    if (s->value && s->value->kind == LAMBDA)
        fail("capturing closure local '%s' must be declared with s_ ownership", name);
    if (s->type == VOID)
        fail("variable '%s' cannot have type void", name);
    if (owns_storage) {
        const char *initial = emit_c_value_default(s->type);
        fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(s->type), slot,
                initial ? initial : "{0}");
        emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, s->type);
    }
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    if (owns_storage) {
        if (s->value) {
            Value value = emit_c_lowering_expect(ctx, s->value, s->type);
            fprintf(ctx->output, "    %s = %s;\n", slot, emit_c_lowering_storage_code(value, s->type, 1));
        }
    } else {
        /* The same initializer must also be valid as an assignment
           expression when the local resides in an exception frame. */
        const char *initial = s->value ?
            emit_c_lowering_storage_code(emit_c_lowering_expect(ctx, s->value, s->type), s->type, 1) :
            emit_c_value_default(s->type);
        if (!initial)
            initial = has_nullable_storage(s->type) || struct_for_type(s->type) ?
                      emit_c_format("(%s){0}", emit_c_type(s->type)) : "0";
        if (s->exception_frame_storage)
            fprintf(ctx->output, "    meo_exception_state->%s = %s;\n",
                    emit_c_name("meo_frame_", name), initial);
        else
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(s->type), slot, initial);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    bind_token(&s->token, s->type);
    meo_context->locals->final_site = s->final_site;
    meo_context->locals->exception_frame_storage = s->exception_frame_storage;
}
