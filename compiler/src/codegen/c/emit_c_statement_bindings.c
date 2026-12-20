#include "compiler.h"
#include "emit_c_statement_internal.h"
#include "emit_c_builtin.h"
#include "emit_c_callable.h"
#include "emit_c_closure.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

/* Named contracts describe fields and returns. Local construction also
   accepts a factory-specific pointer signature or an initially closed owner. */
typedef enum { RESOURCE_NAMED, RESOURCE_FACTORY, RESOURCE_CLOSED } ResourceContractKind;

static Function *resource_release(EmitCContext *ctx, Token name, ResourceContractKind kind,
                                  Function *factory) {
    Function *release = find_function(name);
    if (!release || !release->external || !release->parameters ||
        release->parameters->next || release->external_owned_result ||
        release->external_borrowed_result ||
        (release->external_result != VOID &&
         !(release->external_result == C_INT && release->parameters->native_release_nonzero)))
        fail(kind == RESOURCE_NAMED ? "NativeResource contract requires an external release function" :
                                      "NativeResource release function must have a matching pointer signature");

    Binding *parameter = release->parameters;
    int status = parameter->native_release_nonzero;
    int raw = parameter->type == NATIVE_PTR && !parameter->native_pointer;
    int typed = (parameter->native_pointer == 1 || parameter->native_pointer == 2) &&
                !parameter->native_erased_pointer && !parameter->native_owned_out &&
                !parameter->native_struct_array;
    if (kind == RESOURCE_FACTORY) {
        if (factory->external_owned_result) {
            if (!typed || parameter->type != factory->external_result ||
                parameter->native_pointer != (factory->external_owned_result == 2 ? 1 : 2))
                fail("NativeResource release function must have a matching pointer signature");
        } else if (!raw) {
            fail("NativeResource release function must have signature void (NativePtr)");
        }
    } else if (kind == RESOURCE_NAMED && (!typed || parameter->native_nullable)) {
        fail("NativeResource contract requires an exact typed release pointer");
    } else if (kind == RESOURCE_CLOSED && !(raw && status) && (!typed || parameter->native_nullable)) {
        fail("closed NativeResource release function must have an exact typed pointer signature");
    }
    require_visible(name, release->exported);
    release->external_called = 1;
    emit_c_note_native(ctx, release);
    if ((typed || status) && !release->native_release_thunk)
        release->native_release_thunk = ++ctx->temporary_id;
    return release;
}

Function *emit_c_resource_contract(EmitCContext *ctx, Token name) {
    return resource_release(ctx, name, RESOURCE_NAMED, NULL);
}

void emit_c_bind_resource(Binding *binding, Function *release) {
    Binding *parameter = release->parameters;
    binding->native_resource_release = release;
    binding->native_resource_pointee = parameter->native_pointer ? parameter->type : INVALID;
    binding->native_resource_const = parameter->native_pointer == 1;
}

const char *emit_c_resource_callback(Function *release) {
    if (!release->native_release_thunk)
        return emit_c_function_name(release);
    return emit_c_format("vo_native_release_thunk_%d", release->native_release_thunk);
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
    if (emit_c_resource_contract(ctx, function->native_result_release) != release)
        fail("NativeResource release contracts do not match");
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *receiver = "";
    if (function->owner && !function->static_method) {
        Binding *binding = object_binding(call->left);
        const char *handle = emit_c_lowering_acquire_weak(ctx, call->left, binding->class_type, 0);
        receiver = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
        emit_c_lowering_track_weak(ctx, receiver);
        if (call->weak_access)
            fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", receiver);
    }
    const char *args_scope = call->weak_access ? emit_c_lowering_cleanup_mark(ctx) : NULL;
    const char *arguments = emit_c_lowering_arguments(ctx, call, call->arguments, function, receiver);
    if (call->weak_access)
        fprintf(ctx->output, "    if (vo_weak_target(%s))\n", receiver);
    fprintf(ctx->output, "    %s(&%s%s%s);\n", emit_c_function_name(function), owner,
            *arguments ? ", " : "", arguments);
    if (call->weak_access) {
        emit_c_lowering_cleanup_to(ctx, args_scope);
        fputs("    }\n", ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
}

const char *emit_c_resource_provider(Binding *field, const char *parent) {
    Binding *provider = field->resource_provider;
    if (!provider) return "NULL";
    return emit_c_format("&((%s *)vo_resource_parent((VoObject *)%s))->%s",
                         emit_c_symbol("vo_class_", provider->declaring_class->name), parent,
                         emit_c_name("vo_field_", provider->name));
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
            held = emit_c_name("vo_v_", receiver->name);
        } else {
            const char *handle = emit_c_lowering_acquire_weak(ctx, base, receiver->class_type, 0);
            held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
            emit_c_lowering_track_weak(ctx, held);
        }
        *parent = emit_c_format("vo_weak_target(%s)", held);
    } else {
        if (base->kind != VARIABLE || receiver->type != OBJECT || !receiver->class_type)
            fail("NativeResource field move requires a strong local class receiver");
        *parent = emit_c_name("vo_v_", receiver->name);
    }
    Function *release = emit_c_resource_contract(ctx, field->native_resource_contract);
    emit_c_bind_resource(field, release);
    const char *checked = expression->weak_access ? emit_c_format("vo_resource_parent(%s)", *parent) : *parent;
    *slot = emit_c_lowering_field_code(expression, checked);
    return field;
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
    if (s->list_constructor != LIST_NATIVE_CALLBACK || !third || third->next ||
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
    if (!handler || handler->external || handler->generic_template || handler->closure_invoke ||
        handler->owner || handler->struct_owner || handler->type != VOID ||
        handler->parameters->type != INTEGER || handler->parameters->named_parameter ||
        handler->builtin_console || handler->builtin_file || handler->builtin_process)
        fail("NativeCallback requires a named non-generic Vo4 handler with signature void (int64)");
    start->external_called = stop->external_called = 1;
    emit_c_note_native(ctx, start);
    emit_c_note_native(ctx, stop);
    ctx->callbacks = 1;
    const char *owner = emit_c_name("vo_owner_", s->token.text);
    fprintf(ctx->output, "    VoOwner %s;\n    VoNativeCallback *%s = vo_callback_new(&%s, %s, %s, %s);\n",
            owner, emit_c_name("vo_v_", s->token.text), owner, emit_c_function_name(start),
            emit_c_function_name(stop), emit_c_function_name(handler));
    bind(s->token.text, OBJECT);
    ctx->this_live = 0;
    locals->list_type = LIST_NATIVE_CALLBACK;
    locals->native_resource_release = stop;
    locals->class_name = s->class_name;
}

void emit_c_statement_own(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    if (s->list_type == LIST_NATIVE_CALLBACK) {
        emit_callback_local(ctx, s);
        return;
    }
    if (tcp_type(s->list_type)) {
        emit_c_tcp_local(ctx, s);
        return;
    }
    if (s->value->kind == LAMBDA && s->value->lambda->task_body) {
        Class *type = reference_class(s->class_name, s->list_type);
        emit_c_launch_task(ctx, s->value, type, emit_c_name("vo_v_", name));
        bind(name, OBJECT);
        locals->class_type = type;
        return;
    }
    if (s->list_type == LIST_NATIVE_VIEW) {
        Expression *source = s->value->arguments;
        Expression *offset = source ? source->next : NULL;
        Expression *count = offset ? offset->next : NULL;
        if (s->list_constructor != LIST_NATIVE_VIEW || !source || !offset || !count ||
            count->next || source->argument_label || offset->argument_label || count->argument_label)
            fail("NativeView constructor expects a strong buffer/resource local, offset, and count");
        Binding *backing = source->kind == VARIABLE ? find_local(source->token.text) : NULL;
        if (!backing || (backing->type != OBJECT && !resource_borrowed(backing)) ||
            (backing->list_type != LIST_NATIVE_BUFFER && backing->list_type != LIST_NATIVE_RESOURCE))
            fail("NativeView requires a strong NativeBuffer or NativeResource local");
        int resource = backing->list_type == LIST_NATIVE_RESOURCE;
        if (resource && !s->value->unsafe_context)
            fail("NativeView of NativeResource requires an unsafe block and a native extent/lifetime contract");
        Value start = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, offset, INTEGER));
        Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, count, INTEGER));
        const char *owner = emit_c_name("vo_owner_", name);
        fprintf(ctx->output, "    VoOwner %s;\n"
                "    VoNativeView *%s = vo_native_view_new(&%s, (VoObject *)%s, %d, %d, %s, %s);\n",
                owner, emit_c_name("vo_v_", name), owner,
                resource_borrowed(backing) ? backing->native_resource_code : emit_c_name("vo_v_", backing->name),
                resource, resource && backing->native_resource_const, start.code, length.code);
        bind(name, OBJECT);
        locals->list_type = LIST_NATIVE_VIEW;
        locals->native_resource_const = resource && backing->native_resource_const;
        return;
    }
    StructType *owned_type = struct_for_type(s->type);
    if (owned_type && owned_type->callable_type) {
        if (!s->value || s->value->kind != LAMBDA)
            fail("strong callable local '%s' requires a closure literal", name);
        emit_c_lower_lambda(ctx, s->value, s->type, name, NULL, NULL);
        bind(name, s->type);
        locals->closure_owner = 1;
        return;
    }
    if (s->list_type == LIST_UTF8_DECODER) {
        if (s->list_constructor != LIST_UTF8_DECODER ||
            token_module(s->constructor) != token_module(s->class_name) || s->value->arguments)
            fail("Utf8Decoder constructor expects no arguments");
        const char *owner = emit_c_name("vo_owner_", name);
        fprintf(ctx->output, "    VoOwner %s;\n    VoUtf8Decoder *%s = vo_utf8_decoder_new(&%s);\n",
                owner, emit_c_name("vo_v_", name), owner);
        bind(name, OBJECT);
        locals->list_type = LIST_UTF8_DECODER;
        locals->class_name = s->class_name;
        return;
    }
    if (s->list_type == LIST_CHILD_PROCESS) {
        if (vo4_disabled_features & VO4_DISABLE_PROCESS_CHILDREN)
            fail("child processes are not supported by the Linux driver yet");
        Expression *executable = s->value->arguments;
        Expression *arguments = executable ? executable->next : NULL;
        if (s->list_constructor != LIST_CHILD_PROCESS ||
            token_module(s->constructor) != token_module(s->class_name) ||
            !executable || !arguments || arguments->next ||
            executable->argument_label || arguments->argument_label)
            fail("ChildProcess constructor expects an executable and a local List<string>");
        Binding *list = arguments->kind == VARIABLE ? find_local(arguments->token.text) : NULL;
        if (!list || (list->type != OBJECT && list->type != WEAK) ||
            list->list_type != value_list_type(TEXT))
            fail("ChildProcess constructor requires a local List<string>");
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Value command = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, executable, TEXT));
        const char *owner = emit_c_name("vo_owner_", name);
        const char *child = emit_c_name("vo_v_", name);
        const char *result = emit_c_format("vo_child_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoOwner %s;\n    VoChildProcess *%s = vo_child_new(&%s);\n",
                owner, child, owner);
        const char *list_code = emit_c_name("vo_v_", list->name);
        if (list->type == WEAK)
            list_code = emit_c_format("(VoEmbeddedList *)vo_weak_target(%s)", list_code);
        fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_start(%s, %s, %s);\n",
                result, child, command.code, list_code);
        emit_c_builtin_process_error(ctx, s->token, token_module(s->class_name), result);
        fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", owner);
        emit_c_lowering_cleanup_to(ctx, boundary);
        fprintf(ctx->output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner, child);
        bind(name, OBJECT);
        locals->list_type = LIST_CHILD_PROCESS;
        locals->class_name = s->class_name;
        ctx->this_live = 0;
        return;
    }
    if (s->list_type == LIST_NATIVE_RESOURCE) {
        Expression *factory = s->value->arguments;
        Expression *release = factory ? factory->next : NULL;
        if (s->list_constructor == LIST_NATIVE_RESOURCE && factory &&
            factory->kind == TRANSFER && factory->left->kind == FIELD &&
            !release && !factory->argument_label) {
            const char *parent, *slot;
            Binding *field = emit_c_resource_field(ctx, factory->left, &parent, &slot);
            emit_c_require_transferable_field(field);
            Function *closer = field->native_resource_release;
            const char *owner = emit_c_name("vo_owner_", name);
            const char *resource = emit_c_name("vo_v_", name);
            const char *callback = emit_c_resource_callback(closer);
            int status = closer->parameters->native_release_nonzero;
            fprintf(ctx->output, "    (void)vo_native_resource_borrow((VoNativeResource *)%s);\n"
                    "    VoOwner %s;\n"
                    "    VoNativeResource *volatile %s = vo_native_resource_new_status(&%s, %s, %s);\n"
                    "    vo_native_resource_take_field((VoObject *)%s, &%s, &%s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    slot, owner, resource, owner, status ? "NULL" : callback,
                    status ? callback : "NULL", parent, slot, owner, resource, owner);
            bind(name, OBJECT);
            locals->list_type = LIST_NATIVE_RESOURCE;
            emit_c_bind_resource(locals, closer);
            ctx->this_live = 0;
            return;
        }
        if (s->list_constructor == LIST_NATIVE_RESOURCE && factory &&
            factory->kind == TRANSFER && (factory->left->kind == CALL || factory->left->kind == METHOD) &&
            !release && !factory->argument_label) {
            Expression *call = factory->left;
            Function *function = emit_c_resource_callee(call);
            if (!function || !function->native_result_release.text)
                fail("NativeResource transfer requires an internal resource-returning function");
            Function *closer = emit_c_resource_contract(ctx, function->native_result_release);
            const char *owner = emit_c_name("vo_owner_", name);
            const char *resource = emit_c_name("vo_v_", name);
            const char *callback = emit_c_resource_callback(closer);
            int status = closer->parameters->native_release_nonzero;
            fprintf(ctx->output, "    VoOwner %s;\n"
                    "    VoNativeResource *volatile %s = vo_native_resource_new_status(&%s, %s, %s);\n",
                    owner, resource, owner, status ? "NULL" : callback, status ? callback : "NULL");
            emit_c_resource_call(ctx, call, function, closer, owner);
            fprintf(ctx->output, "    %s = (VoNativeResource *)%s.object;\n", resource, owner);
            bind(name, OBJECT);
            locals->list_type = LIST_NATIVE_RESOURCE;
            emit_c_bind_resource(locals, closer);
            ctx->this_live = 0;
            return;
        }
        if (s->list_constructor == LIST_NATIVE_RESOURCE && factory &&
            factory->kind == TRANSFER && !release && !factory->argument_label) {
            Binding *source = factory->left->kind == VARIABLE ?
                              find_local(factory->left->token.text) : NULL;
            if (resource_borrowed(source)) fail("cannot transfer a weak resource parameter");
            if (!source || source->type != OBJECT || source->list_type != LIST_NATIVE_RESOURCE)
                fail("NativeResource move requires transfer of a strong NativeResource local");
            const char *owner = emit_c_name("vo_owner_", name);
            const char *resource = emit_c_name("vo_v_", name);
            /* Moving ownership also moves the implicit release into this scope. */
            emit_c_note_native(ctx, source->native_resource_release);
            const char *source_owner = emit_c_name("vo_owner_", source->name);
            const char *source_resource = emit_c_name("vo_v_", source->name);
            fprintf(ctx->output, "    (void)vo_native_resource_borrow(%s);\n",
                    source_resource);
            fprintf(ctx->output, "    VoOwner %s;\n"
                    "    VoNativeResource *volatile %s = vo_native_resource_new_status(&%s, %s->release, %s->release_status);\n"
                    "    vo_native_resource_move_local(&%s, &%s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    owner, resource, owner, source_resource, source_resource,
                    source_owner, owner, source_resource, source_owner, resource, owner);
            bind(name, OBJECT);
            locals->list_type = LIST_NATIVE_RESOURCE;
            emit_c_bind_resource(locals, source->native_resource_release);
            ctx->this_live = 0;
            return;
        }
        if (s->list_constructor != LIST_NATIVE_RESOURCE || !factory || !release ||
            release->next || factory->argument_label || release->argument_label)
            fail("NativeResource constructor expects a factory call and release function");
        int closed = emit_c_is_null(factory);
        if (!closed && (factory->kind != CALL || factory->weak_access || factory->type_arguments ||
            !factory->left || factory->left->kind != VARIABLE ||
            find_local(factory->left->token.text)))
            fail("NativeResource requires a direct external factory call");
        Function *opener = closed ? NULL : find_function_call(factory);
        if (!closed && (!opener || !opener->external ||
            (!opener->external_owned_result &&
             (opener->external_result != NATIVE_PTR || opener->external_borrowed_result))))
            fail("NativeResource requires a direct external factory call returning NativePtr or c_owned pointer");
        if (!closed && !factory->unsafe_context)
            fail("call to external function '%s' requires an unsafe block", opener->name.text);
        for (Expression *argument = factory->arguments; argument; argument = argument->next)
            if (argument->argument_label && !find_local(argument->argument_label))
                fail("external function '%s' does not accept named arguments", opener->name.text);
        if (release->kind != VARIABLE || find_local(release->token.text))
            fail("NativeResource requires an external release function");
        Function *closer = resource_release(ctx, release->token,
                                            closed ? RESOURCE_CLOSED : RESOURCE_FACTORY, opener);
        if (opener)
            opener->external_called = 1;
        int status = closer->parameters->native_release_nonzero;
        const char *owner = emit_c_name("vo_owner_", name);
        const char *resource = emit_c_name("vo_v_", name);
        const char *callback = emit_c_resource_callback(closer);
        fprintf(ctx->output, "    VoOwner %s;\n    VoNativeResource *volatile %s = vo_native_resource_new_status(&%s, %s, %s);\n",
                owner, resource, owner, status ? "NULL" : callback, status ? callback : "NULL");
        if (!closed) {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            NativeBorrow *borrows = NULL;
            const char *arguments = emit_c_lowering_native_arguments(ctx, NULL, factory->arguments, opener, "", &borrows);
            const char *call = emit_c_commit_native_transfer(ctx, factory->arguments, opener,
                emit_c_format("%s(%s)", emit_c_function_name(opener), arguments));
            const char *result = emit_c_format("vo_native_factory_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    void *%s = (void *)%s;\n", result, call);
            const char *output_error = emit_c_acquire_native_outputs(ctx, factory->arguments, opener, borrows, result);
            const char *result_alias = emit_c_guard_native_factory_result(ctx, factory->arguments, opener, result);
            /* No fallible work between acquiring a distinct handle and owning it. */
            fprintf(ctx->output, "    if (!%s) vo_native_resource_acquire(%s, %s);\n", result_alias, resource, result);
            fprintf(ctx->output, "    if (%s) { fputs(\"VO4 native factory result aliases a borrowed NativeResource handle\\n\", stderr); vo_cleanup_and_exit(); }\n", result_alias);
            if (output_error)
                fprintf(ctx->output, "    if (%s) { fputs(\"VO4 native owned output aliases an owned handle\\n\", stderr); vo_cleanup_and_exit(); }\n", output_error);
            emit_c_validate_native_borrows(ctx, factory->arguments, opener, borrows);
            emit_c_lowering_cleanup_to(ctx, boundary);
        }
        bind(name, OBJECT);
        locals->list_type = LIST_NATIVE_RESOURCE;
        emit_c_bind_resource(locals, closer);
        ctx->this_live = 0;
        return;
    }
    Class *class_type = reference_class(s->class_name, s->list_type);
    const char *type_name;
    const char *owner_name;
    if (!s->list_type)
        require_concrete(class_type);
    if (s->list_constructor != s->list_type ||
        reference_class(s->constructor, s->list_constructor) != class_type)
        fail("constructor must match %s '%s'", s->list_type ? "list type" : "class",
             emit_c_lowering_reference_type_name(class_type, s->list_type));
    type_name = nested_list(s->list_type) || class_type ? emit_c_child_symbol(class_type, s->list_type) : NULL;
    owner_name = emit_c_name("vo_owner_", name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *arguments;
    if (class_type && class_type->channel_message) {
        Expression *capacity = s->value->arguments;
        if (!capacity || !capacity->next || capacity->next->next ||
            capacity->argument_label || capacity->next->argument_label)
            fail("Channel<T> requires message and byte limits");
        Value count = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, capacity, INTEGER));
        Value bytes = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, capacity->next, INTEGER));
        arguments = emit_c_format("%s, %s", count.code, bytes.code);
    } else if (s->list_type == LIST_NATIVE_BUFFER) {
        Expression *size = s->value->arguments;
        if (!size || size->next || size->argument_label)
            fail("NativeBuffer constructor expects one positional size");
        arguments = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, size, INTEGER)).code;
    } else {
        if (!s->list_type && class_type)
            s->value->direct_call = class_type->constructor;
        arguments = emit_c_lowering_constructor_arguments(ctx, class_type, s->list_type, s->value->arguments);
    }
    bind(name, OBJECT);
    locals->class_type = class_type;
    locals->list_type = s->list_type;
    if (!s->list_type && class_type) {
        s->resource_class = class_type;
        locals->local_owner = s;
        if (!class_type->constructor && !class_type->base)
            s->local_class = class_type;
    }
    fprintf(ctx->output, "    VoOwner %s;\n", owner_name);
    if (s->list_type == LIST_NATIVE_BUFFER)
        fprintf(ctx->output, "    VoNativeBuffer *%s = vo_native_buffer_new(&%s, %s);\n",
                emit_c_name("vo_v_", name), owner_name, arguments);
    else if (s->list_type < 0)
        fprintf(ctx->output, "    VoValueMap *%s = vo_map_new_owner(&%s, &vo_map_type_%d);\n",
                emit_c_name("vo_v_", name), owner_name, -s->list_type);
    else if (s->list_type >= LIST_WEAK)
        fprintf(ctx->output, "    VoEmbeddedList *%s = vo_list_new_stored(&%s, %s);\n",
                emit_c_name("vo_v_", name), owner_name, emit_c_lowering_list_storage_arguments(s->list_type));
    else
        fprintf(ctx->output, "    %s *%s = %s(&%s, &%s_type);\n",
                s->list_type ? "VoEmbeddedList" : type_name, emit_c_name("vo_v_", name),
                s->list_type ? "vo_list_new_owner" : "vo_new_owner", owner_name, type_name);
    if (!s->list_type)
        emit_c_lowering_class_field_defaults(ctx, class_type, emit_c_name("vo_v_", name));
    if (class_type && class_type->channel_message)
        fprintf(ctx->output, "    vo_channel_init(%s, %s);\n", emit_c_name("vo_v_", name), arguments);
    if (!s->list_type && class_type->constructor)
        emit_c_lowering_call_constructor(ctx, class_type, emit_c_name("vo_v_", name), arguments);
    if (!s->list_type && class_type->constructor)
        ctx->this_live = 0;
    fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", owner_name);
    emit_c_lowering_cleanup_to(ctx, boundary);
    fprintf(ctx->output, "    vo_track_owner(&%s, (VoObject *)%s);\n", owner_name, emit_c_name("vo_v_", name));
}

void emit_c_statement_observe(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    Class *class_type = reference_class(s->class_name, s->list_type);
    const char *slot = emit_c_name("vo_v_", name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *initial = emit_c_lowering_acquire_weak(ctx, s->value, class_type, s->list_type);
    bind(name, WEAK);
    locals->class_type = class_type;
    locals->list_type = s->list_type;
    fprintf(ctx->output, "    VoWeakControl *%s = %s;\n", slot, initial);
    emit_c_lowering_cleanup_to(ctx, boundary);
    emit_c_lowering_track_weak(ctx, slot);
}

void emit_c_statement_declare(EmitCContext *ctx, Statement *s) {
    const char *name = s->token.text;
    const char *slot = emit_c_name("vo_v_", name);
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
        const char *initial = has_nullable_storage(s->type) || struct_for_type(s->type) ? "{0}" : "0";
        const char *default_value = emit_c_value_default(s->type);
        if (default_value)
            initial = default_value;
        if (s->value)
            initial = emit_c_lowering_storage_code(emit_c_lowering_expect(ctx, s->value, s->type), s->type, 1);
        if (s->exception_frame_storage)
            fprintf(ctx->output, "    vo_exception_state->%s = %s;\n",
                    emit_c_name("vo_frame_", name), initial);
        else
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(s->type), slot, initial);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    bind(name, s->type);
}

