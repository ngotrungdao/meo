#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

/* A provider owns its exception constructor. Keep the intrinsic site in
   diagnostics and follow the ordinary call graph for retention and effects. */
static void emit_provider_error(EmitCContext *ctx, Token token, Module *module,
                                const char *result, const char *label, const char *detail) {
    Function *raise = module->raise_error;
    if (!raise) fail("missing error adapter for std.%s", module->name);
    emit_c_note_call(ctx, raise, NULL, NULL);
    fprintf(ctx->output, "    if (%s.%s) { vo_source_line = %d; %s(vo_string_literal(%s.%s), %s.%s); }\n",
            result, label, token.line, emit_c_function_name(raise), result, label, result, detail);
}

void emit_utf8_error(EmitCContext *ctx, Expression *call, const char *result) {
    ctx->features |= USE_NATIVE_CONVERSION;
    emit_provider_error(ctx, call->token, call->conversion_provider, result, "reason", "offset");
}

static int async_adapter(Function *fn) {
    return fn && fn->external && fn->external_result == INTEGER &&
           !fn->external_owned_result && !fn->external_borrowed_result && !fn->external_erased_result;
}

static int async_pointer(Binding *p) {
    return p && p->native_pointer && !p->native_owned_out && !p->native_take_policy &&
           !p->native_release_nonzero && !p->native_erased_pointer && !p->native_nullable &&
           !p->native_struct_array && !p->native_string_depth;
}

static Value emit_buffer_async(EmitCContext *ctx, Expression *call, Binding *binding, const char *buffer) {
    if (!call->unsafe_context)
        fail("NativeBuffer.runAsync requires an unsafe block");
    if (binding->type != OBJECT || call->left->kind != VARIABLE || call->weak_access)
        fail("runAsync requires a strong local NativeBuffer");
    Expression *adapter = call->arguments;
    if (!adapter || adapter->kind != VARIABLE || !adapter->next || call->type_arguments ||
        find_local(adapter->token.text))
        fail("runAsync expects a native adapter, optional resources, optional error buffer and timeout");
    Function *fn = find_function(adapter->token);
    Binding *bytes = async_adapter(fn) ? fn->parameters : NULL;
    Binding *length = bytes ? bytes->next : NULL;
    if (!async_pointer(bytes) || bytes->native_pointer != 2 || bytes->type != TYPE_UINT8 ||
        !length || length->type != INTEGER || length->native_pointer || length->native_erased_pointer)
        fail("runAsync requires an extern C int64 adapter with c_inout uint8 and int64 parameters");
    Expression *timeout = adapter->next;
    const char *handles = "", *errors = "NULL";
    unsigned count = 0;
    Binding *p = length->next;
    /* A lone NativePtr retains the streaming ABI. After handles or
       diagnostics it supplies a cancellation probe for fixed output. */
    int stream = p && p->type == NATIVE_PTR && !p->native_pointer;
    for (; p && p->native_pointer == 1; p = p->next) {
        Binding *owner = timeout->kind == VARIABLE ? find_local(timeout->token.text) : NULL;
        if (!resource_owner(owner) || owner->native_resource_contract.text || !timeout->next)
            fail("runAsync requires a strong local NativeResource");
        if (!async_pointer(p) || owner->native_resource_pointee != p->type)
            fail("runAsync resource does not match the adapter pointer");
        for (Expression *arg = adapter->next; arg != timeout; arg = arg->next)
            if (equal(arg->token.text, timeout->token.text))
                fail("runAsync requires distinct resource owners");
        timeout->resource_parameter = p;
        handles = emit_c_format("%s%s%s", handles, count ? ", " : "", emit_c_name("vo_v_", timeout->token.text));
        ++count;
        timeout = timeout->next;
    }
    int diagnostics = p && p->native_pointer == 2;
    if (diagnostics) {
        Binding *size = p->next;
        if (!async_pointer(p) || p->type != TYPE_UINT8 || !size || size->type != INTEGER ||
            size->native_pointer || size->native_erased_pointer)
            fail("runAsync expects c_inout uint8 and int64 for error data");
        p = size->next;
    }
    if (p && (p->type != NATIVE_PTR || p->native_pointer || p->next ||
              p->native_erased_pointer || p->native_nullable || p->native_take_policy))
        fail("runAsync requires a plain final NativePtr context");
    if (diagnostics || (stream && timeout->next)) {
        Binding *out = timeout->kind == VARIABLE ? find_local(timeout->token.text) : NULL;
        if (!out || out == binding || out->type != OBJECT || out->runtime_type != RT_NATIVE_BUFFER ||
            out->buffer_mode || !timeout->next)
            fail("runAsync requires a distinct strong local NativeBuffer for errors");
        errors = emit_c_name("vo_v_", timeout->token.text);
        timeout = timeout->next;
    }
    if (timeout->next)
        fail("runAsync expects one positional timeout");
    fn->external_called = 1;
    emit_c_note_native(ctx, fn);
    Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER));
    current_this_live = 0;
    if (stream) {
        ctx->current_function->stream_wait = 1;
        ctx->features |= USE_STREAM;
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("vo_stream_wait(%s, %s, %s, %s)", buffer, emit_c_function_name(fn), errors, ms.code), INTEGER});
    }
    ctx->features |= USE_LIBRARY;
    if (!fn->native_async_thunk) fn->native_async_thunk = ++ctx->temporary_id;
    return emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("vo_library_wait(%s, vo_async_thunk_%d, %s, %u, %s, %s)", buffer,
                      fn->native_async_thunk, count ? emit_c_format("(VoNativeResource *[]){%s}", handles) : "NULL",
                      count, errors, ms.code), INTEGER});
}

static const char *ready_timeout(EmitCContext *ctx, Expression *call, Expression *timeout) {
    if (!timeout) return "-1";
    if (timeout->next)
        fail("%s expects at most one positional timeout", call->token.text);
    return emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER)).code;
}

static const char *ready_result(EmitCContext *ctx, Token token, Module *module, const char *call) {
    const char *result = emit_c_format("vo_ready_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    Vo4ReadyResult %s = %s;\n", result, call);
    emit_provider_error(ctx, token, module, result, "operation", "code");
    current_this_live = 0;
    return result;
}

/* Record effects only for evaluated calls, never during type probes. */
BuiltinMethod emit_c_resolve_builtin_method(EmitCContext *ctx, Expression *e, Binding *receiver) {
    BuiltinMethod method = resolve_builtin_method(e, receiver);
    if (method.operation == RUNTIME_WAIT)
        emit_c_note_suspension(ctx, e->token.text);
    return method;
}

/* Materialize operands in source order before the first step. The owner's
   cleanup boundary keeps counted string temporaries alive across retries. */
static const char *ready_factory_arguments(EmitCContext *ctx, ReadyOp *op, Expression **rest) {
    const char *args = op->arity ? emit_c_format("vo_ready_args_%d", ++ctx->temporary_id) : "NULL";
    if (op->arity)
        fprintf(ctx->output, "    Vo4ReadyArgument %s[%u];\n", args, op->arity);
    unsigned index = 0;
    for (ReadyParameter *param = op->parameters; param; param = param->next, ++index) {
        Expression *arg = *rest;
        if (!arg) fail("%s requires %u factory arguments", op->name, op->arity);
        Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arg, param->type));
        if (param->type == TEXT)
            fprintf(ctx->output, "    %s[%u] = (Vo4ReadyArgument){VO4_READY_STRING, "
                    "{.text = {(const char *)%s.bytes, %s.length}}};\n", args, index, value.code, value.code);
        else
            fprintf(ctx->output, "    %s[%u] = (Vo4ReadyArgument){%s, {.%s = %s}};\n", args, index,
                    param->type == BOOL ? "VO4_READY_BOOL" : "VO4_READY_INT64",
                    param->type == BOOL ? "boolean" : "number", value.code);
        *rest = arg->next;
    }
    return args;
}

void emit_c_ready_local(EmitCContext *ctx, Statement *s) {
    Expression *e = s->value;
    Module *module = token_module(s->class_name);
    const char *owner = emit_c_name("vo_owner_", s->token.text);
    const char *out = emit_c_name("vo_v_", s->token.text);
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
    emit_c_use_helper(ctx, &module->ready_uses, op->symbol);
    ctx->features |= USE_READINESS;
    fprintf(ctx->output, "    VoOwner %s;\n    VoReady *%s = vo_ready_new(&%s, &%s);\n",
            owner, out, owner, module->ready_provider);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *call;
    if (source) {
        emit_c_resolve_builtin_method(ctx, e, source);
        const char *timeout = ready_timeout(ctx, e, e->arguments);
        call = emit_c_format("vo_ready_create(%s, %s, %s, (VoString){0}, 0, 1, %s, NULL, 0)", out,
                             emit_c_name("vo_v_", source->name), op->symbol, timeout);
    } else if (op->typed) {
        Expression *rest = e->arguments;
        const char *args = ready_factory_arguments(ctx, op, &rest);
        int wait = op->shape == READY_OPEN_WAIT;
        if (!wait && rest) fail("%s expects %u factory arguments", op->name, op->arity);
        if (wait) emit_c_note_suspension(ctx, op->name);
        const char *timeout = ready_timeout(ctx, e, rest);
        call = emit_c_format("vo_ready_create(%s, NULL, %s, (VoString){0}, 0, %d, %s, %s, %u)",
                             out, op->symbol, wait, timeout, args, op->arity);
    } else {
        Expression *first = e->arguments, *second = first ? first->next : NULL;
        int wait = op->shape == READY_OPEN_WAIT;
        if (!second || (!wait && second->next))
            fail("%s expects a string and int64%s", op->name, wait ? " and optional timeout" : "");
        Value text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first, TEXT));
        Value number = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, second, INTEGER));
        if (wait) emit_c_note_suspension(ctx, op->name);
        const char *timeout = ready_timeout(ctx, e, second->next);
        call = emit_c_format("vo_ready_create(%s, NULL, %s, %s, %s, %d, %s, NULL, 0)",
                             out, op->symbol, text.code, number.code, wait, timeout);
    }
    ready_result(ctx, e->token, module, call);
    emit_c_lowering_cleanup_to(ctx, boundary);
    bind_declaration(s, OBJECT, NULL);
}

typedef struct {
    const char *buffer, *offset, *length;
} BufferRange;

/* Callers validate arity. Evaluate offset and length once in source order. */
static BufferRange buffer_range(EmitCContext *ctx, Expression *first, const char *method, int writes) {
    Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
    if (!buffer || buffer->type != OBJECT || buffer->runtime_type != RT_NATIVE_BUFFER)
        fail("%s requires a strong NativeBuffer local", method);
    if (writes) require_buffer_write(buffer);
    Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
    Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next->next, INTEGER));
    return (BufferRange){emit_c_name("vo_v_", buffer->name), offset.code, length.code};
}

static Value ready_method(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod resolved) {
    if (e->kind != METHOD || e->weak_access || e->left->kind != VARIABLE || binding->type != OBJECT)
        fail("%s requires a direct call on a strong local", e->token.text);
    const char *receiver = emit_c_name("vo_v_", binding->name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *method = e->token.text;
    ReadyOp *op = ready_operation(NULL, binding->runtime_type, method);
    int close = resolved.result == VOID;
    if (op && op->symbol) emit_c_use_helper(ctx, &token_module(binding->class_name)->ready_uses, op->symbol);
    const char *call = NULL;
    if (resolved.result == INVALID)
        fail("%s requires a strong local initializer", method);
    if (resolved.operation == RUNTIME_METHOD) {
        if (e->arguments) fail("%s expects no arguments", method);
        call = close ? emit_c_format("vo_ready_close(%s)", receiver) :
                       emit_c_format("vo_ready_query(%s, %s)", receiver, op->symbol);
    } else {
        Expression *first = e->arguments;
        if (!first || !first->next || !first->next->next)
            fail("%s expects a buffer, offset, length and optional timeout", method);
        BufferRange range = buffer_range(ctx, first, method, resolved.writes_buffer);
        const char *timeout = ready_timeout(ctx, e, first->next->next->next);
        call = emit_c_format("vo_ready_transfer(%s, %s, %s, %s, %s, %s, %d)", receiver,
                             op->symbol, range.buffer, range.offset, range.length, timeout, resolved.writes_buffer);
    }
    const char *result = ready_result(ctx, e->token, token_module(binding->class_name), call);
    emit_c_lowering_cleanup_to(ctx, boundary);
    if (close) return (Value){"(void)0", VOID};
    return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.value", result), INTEGER});
}

/* Check the destination before evaluating a possibly effectful RHS. The
   setter rechecks the backing storage after the RHS has run. */
Value emit_c_runtime_index(EmitCContext *ctx, Expression *e, Binding *binding, Expression *assignment) {
    int view = binding->runtime_type == RT_NATIVE_VIEW;
    const char *object = emit_c_name("vo_v_", binding->name);
    const char *kind = view ? "view" : "buffer";
    Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->right, INTEGER));
    if (!assignment)
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("vo_native_%s_get(%s, %s)", kind, object, index.code), INTEGER});
    if (view)
        fprintf(ctx->output, "    (void)vo_native_view_check(%s, %s, 1);\n", object, index.code);
    else
        fprintf(ctx->output, "    vo_native_buffer_check(%s, %s);\n", object, index.code);
    Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, assignment, INTEGER));
    fprintf(ctx->output, "    vo_native_%s_set(%s, %s, %s);\n", kind, object, index.code, value.code);
    return (Value){NULL, VOID};
}

Value emit_c_runtime_method(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod resolved) {
    if (binding->runtime_type == RT_NATIVE_CALLBACK) {
        const char *method = e->token.text;
        if (e->kind != METHOD || e->weak_access || e->type_arguments ||
            e->left->kind != VARIABLE || binding->type != OBJECT)
            fail("%s requires a direct call on a strong NativeCallback local", method);
        if (e->arguments)
            fail("%s expects no arguments", method);
        const char *owner = emit_c_name("vo_v_", binding->name);
        if (equal(method, "close")) {
            emit_c_note_native(ctx, binding->native_resource_release);
            current_this_live = 0;
            fprintf(ctx->output, "    vo_callback_stop(%s);\n", owner);
            return (Value){"(void)0", VOID};
        }
        if (equal(method, "isOpen"))
            return emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_callback_is_open(%s)", owner), BOOL});
        current_this_live = 0;
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_callback_dispatch(%s)", owner), BOOL});
    }
    if (ready_owner(binding->runtime_type))
        return ready_method(ctx, e, binding, resolved);
    if (binding->runtime_type == RT_NATIVE_VIEW) {
        if (e->arguments) fail("NativeView supports only count() and indexed byte access");
        const char *view = emit_c_name("vo_v_", binding->name);
        return (Value){emit_c_format("(int64_t)%s->length", view), INTEGER};
    }
    if (binding->runtime_type == RT_NATIVE_RESOURCE) {
        const char *resource;
        const char *slot = NULL;
        if (resource_borrowed(binding)) {
            resource = binding->native_resource_code;
        } else if (binding->native_resource_contract.text) {
            const char *parent;
            binding = emit_c_resource_field(ctx, e->left, &parent, &slot);
            resource = emit_c_format("((VoNativeResource *)%s)", slot);
            if (e->left->weak_access) slot = emit_c_format("(%s && %s)", parent, slot);
        } else {
            resource = emit_c_name("vo_v_", e->left->token.text);
        }
        if (resolved.operation == RUNTIME_WAIT) {
            if (!e->unsafe_context || e->weak_access || e->type_arguments || slot ||
                !resource_owner(binding) || e->left->kind != VARIABLE || binding->native_resource_pointee != TYPE_UINT8)
                fail("waitReady requires an unsafe block and a strong local uint8 NativeResource");
            if (binding->native_resource_const)
                fail("waitReady requires a mutable NativeResource");
            require_positional_arguments(e);
            Expression *adapter = e->arguments;
            if (!adapter || adapter->kind != VARIABLE || find_local(adapter->token.text) ||
                !adapter->next || adapter->next->next)
                fail("waitReady expects a native adapter and timeout");
            Function *fn = find_function(adapter->token);
            Binding *state = async_adapter(fn) ? fn->parameters : NULL;
            Binding *id = state ? state->next : NULL;
            if (!async_pointer(state) || state->native_pointer != 2 || state->type != TYPE_UINT8 ||
                !id || id->type != TYPE_UINT64 || id->native_pointer || id->native_erased_pointer || id->next)
                fail("waitReady requires an extern C int64 adapter with c_inout uint8 and uint64 parameters");
            fn->external_called = 1;
            emit_c_note_native(ctx, fn);
            Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, adapter->next, INTEGER));
            current_this_live = 0;
            ctx->features |= USE_READINESS;
            return emit_c_lowering_temporary(ctx, (Value){
                emit_c_format("vo_ready_local(%s, %s, %s)", resource, emit_c_function_name(fn), ms.code), INTEGER});
        }
        if (e->conversion == NATIVE_BOUNDED_COPY) {
            if (!e->unsafe_context)
                fail("NativeResource.copyUtf8Z requires an unsafe block");
            if (!e->arguments || e->arguments->next)
                fail("NativeResource.copyUtf8Z expects one positional bound");
            const char *result = emit_c_format("vo_native_string_result_%d", ++ctx->temporary_id);
            const char *present = NULL, *boundary = NULL;
            if (resource_borrowed(binding)) {
                present = emit_c_format("vo_present_%d", ++ctx->temporary_id);
                fprintf(ctx->output, "    VoNativeStringResult %s = {0};\n"
                        "    int %s = 0;\n    if (%s) {\n", result, present, resource);
                boundary = emit_c_lowering_cleanup_mark(ctx);
            }
            Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
            if (slot)
                fprintf(ctx->output, "    if (!%s) { fputs(\"VO4 native resource is closed\\n\", stderr); vo_cleanup_and_exit(); }\n", slot);
            if (present) {
                fprintf(ctx->output, "    if (%s) { %s = 1; %s = vo_native_copy_utf8z(%s, %s); }\n",
                        resource, present, result, resource, bound.code);
                emit_c_lowering_cleanup_to(ctx, boundary);
                fputs("    }\n", ctx->output);
            } else {
                fprintf(ctx->output, "    VoNativeStringResult %s = vo_native_copy_utf8z(%s, %s);\n",
                        result, resource, bound.code);
            }
            emit_utf8_error(ctx, e, result);
            current_this_live = 0;
            return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), present);
        }
        if (e->arguments || (!equal(e->token.text, "isOpen") && !equal(e->token.text, "close")))
            fail("NativeResource supports only isOpen(), close(), copyUtf8Z() and waitReady()");
        if (equal(e->token.text, "isOpen") && resource_borrowed(binding))
            return emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){
                emit_c_format("(VoMaybeBool){%s != NULL, %s && %s->handle != NULL}",
                              resource, resource, resource), NULL_BOOL}), NULL);
        if (equal(e->token.text, "isOpen"))
            return (Value){slot ? emit_c_format("(%s && %s->handle != NULL)", slot, resource) :
                                  emit_c_format("(%s->handle != NULL)", resource), BOOL};
        emit_c_note_native(ctx, binding->native_resource_release);
        if (resource_borrowed(binding)) fail("cannot close a weak resource parameter");
        if (binding->native_resource_release->parameters->native_release_nonzero)
            return emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){
                slot ? emit_c_format("(%s ? vo_native_resource_close_status(%s) : (VoMaybeInt64){0})", slot, resource) :
                       emit_c_format("vo_native_resource_close_status(%s)", resource), NULL_INTEGER}), NULL);
        if (slot)
            fprintf(ctx->output, "    if (%s) vo_native_resource_close(%s);\n", slot, resource);
        else
            fprintf(ctx->output, "    vo_native_resource_close(%s);\n", resource);
        return (Value){"(void)0", VOID};
    }
    if (binding->runtime_type == RT_NATIVE_BUFFER) {
        const char *buffer = emit_c_name("vo_v_", e->left->token.text);
        if (resolved.operation == RUNTIME_WAIT)
            return emit_buffer_async(ctx, e, binding, buffer);
        int read = e->conversion == NATIVE_BUFFER_READ;
        if (read || e->conversion == NATIVE_BUFFER_WRITE) {
            Expression *first = e->arguments;
            Expression *start = read ? first : first ? first->next : NULL;
            if (!start || !start->next || start->next->next || first->argument_label ||
                start->argument_label || start->next->argument_label)
                fail(read ? "NativeBuffer.readUtf8 expects offset and length" :
                            "NativeBuffer.writeUtf8 expects text, source offset, and buffer offset");
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *args = buffer;
            if (!read) {
                Value text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first, TEXT));
                args = emit_c_format("%s, %s", buffer, text.code);
            }
            Value a = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, start, INTEGER));
            Value b = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, start->next, INTEGER));
            const char *result = emit_c_format("vo_utf8_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoUtf8Result %s = %s(%s, %s, %s);\n",
                    result, read ? "vo_utf8_read" : "vo_utf8_encode", args, a.code, b.code);
            emit_utf8_error(ctx, e, result);
            emit_c_lowering_cleanup_to(ctx, boundary);
            current_this_live = 0;
            if (read)
                return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
            return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
        }
        if (equal(e->token.text, "resize")) {
            if (!e->arguments || e->arguments->next)
                fail("NativeBuffer.resize expects one positional size");
            Value size = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
            fprintf(ctx->output, "    vo_native_buffer_resize(%s, %s);\n", buffer, size.code);
            return (Value){"(void)0", VOID};
        }
        if (!equal(e->token.text, "count") || e->arguments)
            fail("NativeBuffer supports only count(), resize(), and indexed byte access");
        return (Value){emit_c_format("(int64_t)%s->length", buffer), INTEGER};
    }
    fail("invalid built-in receiver type");
    return (Value){0};
}
