#include "../codegen/c/emit_c_builtin.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

/* A provider owns its exception constructor. Keep the intrinsic site in
   diagnostics and follow the ordinary call graph for retention and effects. */
static void emit_provider_error(EmitCContext *ctx, Token token, Module *module,
                                const char *result, const char *label, const char *detail) {
    Function *raise = module->raise_error;
    if (!raise) fail("missing error adapter for std.%s", module->name);
    emit_c_note_call(ctx, raise, NULL, NULL);
    fprintf(ctx->output, "    if (%s.%s) { meo_source_line = %d; %s(meo_string_literal(%s.%s), %s.%s); }\n",
            result, label, token.line, emit_c_function_name(raise), result, label, result, detail);
}

void emit_utf8_error(EmitCContext *ctx, Expression *call, const char *result) {
    ctx->features |= USE_NATIVE_CONVERSION;
    emit_provider_error(ctx, call->token, call->conversion_provider, result, "reason", "offset");
}

/* Evaluate the receiver in argument order. Later arguments (including the
   timeout) can close, replace or destroy it. Only keep a weak observation
   until the admission expression resolves the original slot again. */
static const char *worker_field(EmitCContext *ctx, Expression *arg) {
    const char *parent, *slot;
    emit_c_resource_field(ctx, arg, &parent, &slot);
    if (arg->weak_access)
        slot = emit_c_format("(%s ? %s : NULL)", parent, slot);
    const char *snapshot = emit_c_format("meo_worker_field_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %sMeoLibraryField %s = meo_library_observe(%s);\n",
            emit_c_internal_local(ctx), snapshot, slot);
    emit_c_lowering_track_weak(ctx, emit_c_format("%s.weak", snapshot));
    return emit_c_format("meo_library_resolve(%s, %s)", snapshot, slot);
}

static Value emit_buffer_async(EmitCContext *ctx, Expression *call, Binding *binding, const char *buffer) {
    BufferWorkerCall worker = resolve_buffer_worker(call, binding);
    Function *fn = worker.function;
    Expression *timeout = worker.timeout;
    const char *errors = worker.errors ? emit_c_name("meo_v_", worker.errors->token.text) : "NULL";
    const char *handles = "";
    const char *scope = NULL;
    unsigned count = worker.handles;
    Expression *arg = call->arguments->next;
    for (unsigned i = 0; i < count; ++i, arg = arg->next) {
        if (arg->kind == FIELD && !scope) scope = emit_c_lowering_cleanup_mark(ctx);
        const char *handle = arg->kind == FIELD ? worker_field(ctx, arg) : emit_c_name("meo_v_", arg->token.text);
        handles = emit_c_format("%s%s%s", handles, i ? ", " : "", handle);
    }
    fn->external_called = 1;
    emit_c_note_native(ctx, fn);
    Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER));
    flow_invalidate_receiver();
    if (worker.stream) {
        ctx->current_function->stream_wait = 1;
        ctx->features |= USE_STREAM;
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("meo_stream_wait(%s, %s, %s, %s)", buffer, emit_c_function_name(fn), errors, ms.code), INTEGER});
    }
    ctx->features |= USE_LIBRARY;
    if (!fn->native_async_thunk) fn->native_async_thunk = ++ctx->temporary_id;
    Value result = emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("meo_library_wait(%s, meo_async_thunk_%d, %s, %u, %s, %s)", buffer,
                      fn->native_async_thunk, count ? emit_c_format("(MeoNativeResource *[]){%s}", handles) : "NULL",
                      count, errors, ms.code), INTEGER});
    if (scope) emit_c_lowering_cleanup_to(ctx, scope);
    return result;
}

static const char *ready_timeout(EmitCContext *ctx, Expression *call, Expression *timeout) {
    if (!timeout) return "-1";
    if (timeout->next)
        fail("%s expects at most one positional timeout", call->token.text);
    return emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER)).code;
}

static const char *ready_result(EmitCContext *ctx, Token token, Module *module, const char *call) {
    const char *result = emit_c_format("meo_ready_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    MeoReadyResult %s = %s;\n", result, call);
    emit_provider_error(ctx, token, module, result, "operation", "code");
    flow_invalidate_receiver();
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
    const char *args = op->arity ? emit_c_format("meo_ready_args_%d", ++ctx->temporary_id) : "NULL";
    if (op->arity)
        fprintf(ctx->output, "    MeoReadyArgument %s[%u];\n", args, op->arity);
    unsigned index = 0;
    for (ReadyParameter *param = op->parameters; param; param = param->next, ++index) {
        Expression *arg = *rest;
        if (!arg) fail("%s requires %u factory arguments", op->name, op->arity);
        Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arg, param->type));
        if (param->type == TEXT)
            fprintf(ctx->output, "    %s[%u] = (MeoReadyArgument){MEO_READY_STRING, "
                    "{.text = {(const char *)%s.bytes, %s.length}}};\n", args, index, value.code, value.code);
        else
            fprintf(ctx->output, "    %s[%u] = (MeoReadyArgument){%s, {.%s = %s}};\n", args, index,
                    param->type == BOOL ? "MEO_READY_BOOL" : "MEO_READY_INT64",
                    param->type == BOOL ? "boolean" : "number", value.code);
        *rest = arg->next;
    }
    return args;
}

void emit_c_ready_local(EmitCContext *ctx, Statement *s) {
    Expression *e = s->value;
    Module *module = token_module(s->class_name);
    const char *owner = emit_c_name("meo_owner_", s->token.text);
    const char *out = emit_c_name("meo_v_", s->token.text);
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
    fprintf(ctx->output, "    MeoOwner %s;\n    MeoReady *%s = meo_ready_new(&%s, &%s);\n",
            owner, out, owner, module->ready_provider);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *parent = "NULL", *text = "(MeoString){0}", *number = "0", *args = "NULL";
    Expression *rest = e->arguments;
    int wait = ready_waits(op);
    if (source) {
        parent = emit_c_name("meo_v_", source->name);
    } else if (op->typed) {
        args = ready_factory_arguments(ctx, op, &rest);
        if (!wait && rest) fail("%s expects %u factory arguments", op->name, op->arity);
    } else {
        Expression *second = rest ? rest->next : NULL;
        if (!second || (!wait && second->next))
            fail("%s expects a string and int64%s", op->name, wait ? " and optional timeout" : "");
        text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, rest, TEXT)).code;
        number = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, second, INTEGER)).code;
        rest = second->next;
    }
    if (wait) emit_c_note_suspension(ctx, op->name);
    const char *timeout = ready_timeout(ctx, e, rest);
    const char *call = emit_c_format("meo_ready_create(%s, %s, %s, %s, %s, %d, %s, %s, %u)",
                                     out, parent, op->symbol, text, number, wait, timeout, args, op->arity);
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
    return (BufferRange){emit_c_name("meo_v_", buffer->name), offset.code, length.code};
}

/* Strong static map and int64 key have already been evaluated. No user
   binding can observe the new stream before the embedded insert commits. */
void emit_c_stream_map_call(EmitCContext *ctx, Expression *e, BuiltinMethod method,
                            const char *map, const char *staged, const char *result, const char *present) {
    ReadyOp *op = method.ready;
    Module *module = op->module;
    Expression *first = op->shape == READY_DERIVE ? e->arguments->next : e->arguments;
    ctx->features |= USE_READINESS;
    emit_c_use_helper(ctx, &module->ready_uses, op->symbol);
    const char *stream = emit_c_format("meo_stream_%d", ++ctx->temporary_id);
    if (op->shape == READY_DERIVE) {
        const char *guard = emit_c_format("meo_stream_guard_%d", ++ctx->temporary_id);
        const char *listener = emit_c_name("meo_v_", first->left->token.text);
        const char *timeout = ready_timeout(ctx, first, first->arguments);
        fprintf(ctx->output, "    meo_map_require(meo_map_check_embedded(%s, &%s.key, 0));\n"
                "    MeoOwner %s;\n    MeoReady *%s = meo_ready_new(&%s, &%s);\n",
                map, staged, guard, stream, guard, module->ready_provider);
        ready_result(ctx, first->token, module,
            emit_c_format("meo_ready_create(%s, %s, %s, (MeoString){0}, 0, 1, %s, NULL, 0)",
                          stream, listener, op->symbol, timeout));
        /* Recheck after the wait. A failed insert still owns the guard. */
        fprintf(ctx->output, "    meo_map_require(meo_map_put_embedded(%s, &%s.key, &%s.header, &%s, 0));\n",
                map, staged, staged, guard);
        return;
    }
    /* No entry pointer survives argument evaluation. An expired observation
       cannot accidentally bind to a new connection under the same key. */
    const char *entry = emit_c_format("meo_peer_entry_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    MeoMapEntry *%s = meo_map_at(%s, &%s.key);\n", entry, map, staged);
    fprintf(ctx->output, "    if (%s) {\n", entry);
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *weak = emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("meo_weak_from_owner(%s->owned)", entry), WEAK}).code;
    emit_c_lowering_track_weak(ctx, weak);
    BufferRange range = buffer_range(ctx, first, op->name, method.writes_buffer);
    const char *timeout = ready_timeout(ctx, e, first->next->next->next);
    fprintf(ctx->output, "    MeoReady *%s = (MeoReady *)meo_weak_target(%s);\n    if (%s) {\n", stream, weak, stream);
    const char *call = emit_c_format(
        "%s->watch ? meo_ready_error(\"busy\", %s.busy) : "
        "meo_ready_transfer(%s, %s, %s, %s, %s, %s, %d)",
        stream, module->ready_provider, stream,
        op->symbol, range.buffer, range.offset, range.length, timeout, method.writes_buffer);
    const char *reply = ready_result(ctx, e->token, module, call);
    fprintf(ctx->output, "    %s = %s.value;\n    %s = 1;\n    }\n", result, reply, present);
    emit_c_lowering_cleanup_to(ctx, scope);
    fputs("    }\n", ctx->output);
}

static Value ready_method(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod resolved) {
    if (e->kind != METHOD || e->weak_access || e->left->kind != VARIABLE || binding->type != OBJECT)
        fail("%s requires a direct call on a strong local", e->token.text);
    const char *receiver = emit_c_name("meo_v_", binding->name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *method = e->token.text;
    ReadyOp *op = resolved.ready;
    int close = resolved.result == VOID;
    if (op && op->symbol) emit_c_use_helper(ctx, &token_module(binding->class_name)->ready_uses, op->symbol);
    const char *call = NULL;
    if (resolved.result == INVALID)
        fail("%s requires a strong local initializer", method);
    if (resolved.operation == RUNTIME_METHOD) {
        if (e->arguments) fail("%s expects no arguments", method);
        call = close ? emit_c_format("meo_ready_close(%s)", receiver) :
                       emit_c_format("meo_ready_query(%s, %s)", receiver, op->symbol);
    } else {
        Expression *first = e->arguments;
        if (!first || !first->next || !first->next->next)
            fail("%s expects a buffer, offset, length and optional timeout", method);
        BufferRange range = buffer_range(ctx, first, method, resolved.writes_buffer);
        const char *timeout = ready_timeout(ctx, e, first->next->next->next);
        call = emit_c_format("meo_ready_transfer(%s, %s, %s, %s, %s, %s, %d)", receiver,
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
    const char *object = emit_c_name("meo_v_", binding->name);
    const char *kind = view ? "view" : "buffer";
    Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->right, INTEGER));
    if (view && binding->buffer_mode == BUFFER_READ) {
        if (assignment) fail("cannot write through a borrowed view");
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("meo_reply_byte(%s, %s)", object, index.code), INTEGER});
    }
    if (!assignment)
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("meo_native_%s_get(%s, %s)", kind, object, index.code), INTEGER});
    if (view)
        fprintf(ctx->output, "    (void)meo_native_view_check(%s, %s, 1);\n", object, index.code);
    else
        fprintf(ctx->output, "    meo_native_buffer_check(%s, %s);\n", object, index.code);
    Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, assignment, INTEGER));
    fprintf(ctx->output, "    meo_native_%s_set(%s, %s, %s);\n", kind, object, index.code, value.code);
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
        const char *owner = emit_c_name("meo_v_", binding->name);
        if (equal(method, "close")) {
            emit_c_note_native(ctx, binding->native_resource_release);
            flow_invalidate_receiver();
            fprintf(ctx->output, "    meo_callback_stop(%s);\n", owner);
            return (Value){"(void)0", VOID};
        }
        if (equal(method, "isOpen"))
            return emit_c_lowering_temporary(ctx, (Value){emit_c_format("meo_callback_is_open(%s)", owner), BOOL});
        flow_invalidate_receiver();
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("meo_callback_dispatch(%s)", owner), BOOL});
    }
    if (ready_owner(binding->runtime_type))
        return ready_method(ctx, e, binding, resolved);
    if (binding->runtime_type == RT_NATIVE_VIEW) {
        if (e->arguments) fail("NativeView supports only count() and indexed byte access");
        const char *view = emit_c_name("meo_v_", binding->name);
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
            resource = emit_c_format("((MeoNativeResource *)%s)", slot);
            if (e->left->weak_access) slot = emit_c_format("(%s && %s)", parent, slot);
        } else {
            resource = emit_c_name("meo_v_", e->left->token.text);
        }
        if (resolved.operation == RUNTIME_WAIT) {
            Function *fn = resolve_resource_wait(e, binding, slot != NULL);
            Expression *adapter = e->arguments;
            fn->external_called = 1;
            emit_c_note_native(ctx, fn);
            Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, adapter->next, INTEGER));
            flow_invalidate_receiver();
            ctx->features |= USE_READINESS;
            return emit_c_lowering_temporary(ctx, (Value){
                emit_c_format("meo_ready_local(%s, %s, %s)", resource, emit_c_function_name(fn), ms.code), INTEGER});
        }
        if (e->conversion == NATIVE_BOUNDED_COPY) {
            if (!e->unsafe_context)
                fail("NativeResource.copyUtf8Z requires an unsafe block");
            if (!e->arguments || e->arguments->next)
                fail("NativeResource.copyUtf8Z expects one positional bound");
            const char *result = emit_c_format("meo_native_string_result_%d", ++ctx->temporary_id);
            const char *present = NULL, *boundary = NULL;
            if (resource_borrowed(binding)) {
                present = emit_c_format("meo_present_%d", ++ctx->temporary_id);
                fprintf(ctx->output, "    MeoNativeStringResult %s = {0};\n"
                        "    int %s = 0;\n    if (%s) {\n", result, present, resource);
                boundary = emit_c_lowering_cleanup_mark(ctx);
            }
            Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
            if (slot)
                fprintf(ctx->output, "    if (!%s) { fputs(\"MEO native resource is closed\\n\", stderr); meo_cleanup_and_exit(); }\n", slot);
            if (present) {
                fprintf(ctx->output, "    if (%s) { %s = 1; %s = meo_native_copy_utf8z(%s, %s); }\n",
                        resource, present, result, resource, bound.code);
                emit_c_lowering_cleanup_to(ctx, boundary);
                fputs("    }\n", ctx->output);
            } else {
                fprintf(ctx->output, "    MeoNativeStringResult %s = meo_native_copy_utf8z(%s, %s);\n",
                        result, resource, bound.code);
            }
            emit_utf8_error(ctx, e, result);
            flow_invalidate_receiver();
            return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), present);
        }
        if (e->arguments || (!equal(e->token.text, "isOpen") && !equal(e->token.text, "close")))
            fail("NativeResource supports only isOpen(), close(), copyUtf8Z() and waitReady()");
        if (equal(e->token.text, "isOpen") && resource_borrowed(binding))
            return emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){
                emit_c_format("(MeoMaybeBool){%s != NULL, %s && %s->handle != NULL}",
                              resource, resource, resource), NULL_BOOL}), NULL);
        if (equal(e->token.text, "isOpen"))
            return (Value){slot ? emit_c_format("(%s && %s->handle != NULL)", slot, resource) :
                                  emit_c_format("(%s->handle != NULL)", resource), BOOL};
        emit_c_note_native(ctx, binding->native_resource_release);
        if (resource_borrowed(binding)) fail("cannot close a weak resource parameter");
        if (binding->native_resource_release->parameters->native_release_nonzero)
            return emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){
                slot ? emit_c_format("(%s ? meo_native_resource_close_status(%s) : (MeoMaybeInt64){0})", slot, resource) :
                       emit_c_format("meo_native_resource_close_status(%s)", resource), NULL_INTEGER}), NULL);
        if (slot)
            fprintf(ctx->output, "    if (%s) meo_native_resource_close(%s);\n", slot, resource);
        else
            fprintf(ctx->output, "    meo_native_resource_close(%s);\n", resource);
        return (Value){"(void)0", VOID};
    }
    if (binding->runtime_type == RT_NATIVE_BUFFER) {
        const char *buffer = emit_c_name("meo_v_", e->left->token.text);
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
            const char *result = emit_c_format("meo_utf8_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    MeoUtf8Result %s = %s(%s, %s, %s);\n",
                    result, read ? "meo_utf8_read" : "meo_utf8_encode", args, a.code, b.code);
            emit_utf8_error(ctx, e, result);
            emit_c_lowering_cleanup_to(ctx, boundary);
            flow_invalidate_receiver();
            if (read)
                return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
            return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
        }
        if (equal(e->token.text, "resize")) {
            if (!e->arguments || e->arguments->next)
                fail("NativeBuffer.resize expects one positional size");
            Value size = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
            fprintf(ctx->output, "    meo_native_buffer_resize(%s, %s);\n", buffer, size.code);
            return (Value){"(void)0", VOID};
        }
        if (!equal(e->token.text, "count") || e->arguments)
            fail("NativeBuffer supports only count(), resize(), and indexed byte access");
        return (Value){emit_c_format("(int64_t)%s->length", buffer), INTEGER};
    }
    fail("invalid built-in receiver type");
    return (Value){0};
}
