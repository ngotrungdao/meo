#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static void emit_utf8_error(EmitCContext *ctx, Token token, const char *result) {
    Token module_name = token;
    module_name.text = "native";
    Module *module = module_builtin(module_name);
    Token name = {NAME, "NativeStringError", 0, NULL, NULL, module};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in NativeStringError type");
    fprintf(ctx->output, "    if (%s.reason) %s((%s){vo_string_literal(%s.reason), %s.offset}, %s, %d);\n",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            result, result, emit_c_quoted_source_path(token.path), token.line);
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
        fail("runAsync expects a native adapter, optional resource and timeout");
    Function *fn = find_function(adapter->token);
    Binding *bytes = fn && fn->external ? fn->parameters : NULL;
    Binding *length = bytes ? bytes->next : NULL;
    if (!async_pointer(bytes) || bytes->native_pointer != 2 || bytes->type != TYPE_UINT8 ||
        !length || length->type != INTEGER || length->native_pointer || length->native_erased_pointer ||
        fn->external_result != INTEGER ||
        fn->external_owned_result || fn->external_borrowed_result)
        fail("runAsync requires an extern C int64 adapter with c_inout uint8 and int64 parameters");
    Expression *timeout = adapter->next;
    const char *handle = "NULL";
    Binding *p = length->next;
    if (p) {
        Binding *owner = timeout->kind == VARIABLE ? find_local(timeout->token.text) : NULL;
        if (!owner || owner->type != OBJECT || owner->runtime_type != RT_NATIVE_RESOURCE ||
            resource_borrowed(owner) || owner->native_resource_contract.text || !timeout->next)
            fail("runAsync requires a strong local NativeResource");
        if (!async_pointer(p) || p->native_pointer != 1 || p->next || owner->native_resource_pointee != p->type)
            fail("runAsync resource does not match the adapter pointer");
        timeout->resource_parameter = p;
        handle = emit_c_name("vo_v_", timeout->token.text);
        timeout = timeout->next;
    }
    if (timeout->next)
        fail("runAsync expects one positional timeout");
    emit_c_note_suspension(ctx, "runAsync");
    ctx->async_library = 1;
    fn->external_called = 1;
    emit_c_note_native(ctx, fn);
    if (!fn->native_async_thunk) fn->native_async_thunk = ++ctx->temporary_id;
    Value ms = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER));
    current_this_live = 0;
    return emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("vo_library_wait(%s, vo_async_thunk_%d, %s, %d, %s)", buffer,
                      fn->native_async_thunk, handle, p != NULL, ms.code), INTEGER});
}

static const char *tcp_timeout(EmitCContext *ctx, Expression *call, Expression *timeout) {
    emit_c_note_suspension(ctx, call->token.text);
    if (!timeout) return "-1";
    if (timeout->next)
        fail("%s expects at most one positional timeout", call->token.text);
    return emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, timeout, INTEGER)).code;
}

static const char *tcp_result(EmitCContext *ctx, Token token, Module *module, const char *call) {
    Token name = {NAME, "NetworkError", 0, NULL, NULL, module};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in NetworkError type");
    const char *result = emit_c_format("vo_tcp_result_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoTcpResult %s = %s;\n"
            "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), %s.code}, %s, %d);\n",
            result, call, result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            result, result, emit_c_quoted_source_path(token.path), token.line);
    current_this_live = 0;
    return result;
}

void emit_c_tcp_local(EmitCContext *ctx, Statement *s) {
    Expression *e = s->value;
    int listener = s->runtime_type == RT_TCP_LISTENER;
    Module *module = token_module(s->class_name);
    const char *owner = emit_c_name("vo_owner_", s->token.text);
    const char *out = emit_c_name("vo_v_", s->token.text);
    require_positional_arguments(e);
    ctx->tcp = 1;
    fprintf(ctx->output, "    VoOwner %s;\n    VoTcp *%s = vo_tcp_new(&%s);\n", owner, out, owner);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *call = NULL;
    if (e->weak_access || e->type_arguments ||
        (e->kind == CALL && e->left && (e->left->kind != VARIABLE || e->left->type_arguments ||
                                         find_local(e->left->token.text))))
        fail("%s requires a direct initializer", s->class_name.text);
    if (e->kind == CALL && e->token.qualified == module &&
        equal(e->token.text, listener ? "listen" : "connectAsync")) {
        Expression *address = e->arguments;
        Expression *port = address ? address->next : NULL;
        if (!port || (listener && port->next))
            fail("%s expects an address and port%s", e->token.text, listener ? "" : " and optional timeout");
        Value host = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, address, TEXT));
        Value number = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, port, INTEGER));
        if (listener)
            call = emit_c_format("vo_tcp_listen(%s, %s, %s)", out, host.code, number.code);
        else {
            const char *timeout = tcp_timeout(ctx, e, port->next);
            call = emit_c_format("vo_tcp_connect(%s, %s, %s, %s)", out, host.code, number.code, timeout);
        }
    } else if (!listener && e->kind == METHOD && equal(e->token.text, "acceptAsync")) {
        Binding *server = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        if (!server || server->type != OBJECT || server->runtime_type != RT_TCP_LISTENER)
            fail("acceptAsync requires a strong TcpListener local");
        const char *timeout = tcp_timeout(ctx, e, e->arguments);
        call = emit_c_format("vo_tcp_accept(%s, %s, %s)", out, emit_c_name("vo_v_", server->name), timeout);
    } else {
        fail(listener ? "TcpListener requires a direct net.listen call" :
                        "TcpStream requires a direct net.connectAsync or TcpListener.acceptAsync call");
    }
    tcp_result(ctx, e->token, module, call);
    emit_c_lowering_cleanup_to(ctx, boundary);
    bind_declaration(s, OBJECT, NULL);
}

static Value tcp_method(EmitCContext *ctx, Expression *e, Binding *binding) {
    if (e->kind != METHOD || e->weak_access || e->left->kind != VARIABLE || binding->type != OBJECT)
        fail("%s requires a direct call on a strong local", e->token.text);
    const char *socket = emit_c_name("vo_v_", binding->name);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *method = e->token.text;
    int close = equal(method, "close");
    int listener = binding->runtime_type == RT_TCP_LISTENER;
    const char *call = NULL;
    if (listener && equal(method, "acceptAsync"))
        fail("acceptAsync requires a strong TcpStream local initializer");
    if (close || (listener && equal(method, "localPort"))) {
        if (e->arguments) fail("%s expects no arguments", method);
        call = emit_c_format("vo_tcp_%s(%s)", close ? "close" : "port", socket);
    } else if (!listener && (equal(method, "readAsync") || equal(method, "writeAsync"))) {
        Expression *first = e->arguments;
        if (!first || !first->next || !first->next->next)
            fail("%s expects a buffer, offset, length and optional timeout", method);
        Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
        if (!buffer || buffer->type != OBJECT || buffer->runtime_type != RT_NATIVE_BUFFER)
            fail("%s requires a strong NativeBuffer local", method);
        Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
        Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next->next, INTEGER));
        const char *timeout = tcp_timeout(ctx, e, first->next->next->next);
        call = emit_c_format("vo_tcp_%s(%s, %s, %s, %s, %s)", equal(method, "readAsync") ? "read" : "write",
                             socket, emit_c_name("vo_v_", buffer->name), offset.code, length.code, timeout);
    } else {
        fail("unknown %s method '%s'", binding->class_name.text, method);
    }
    const char *result = tcp_result(ctx, e->token, token_module(binding->class_name), call);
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

Value emit_c_runtime_method(EmitCContext *ctx, Expression *e, Binding *binding, Type result_type) {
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
        if (!equal(method, "dispatchAsync"))
            fail("unknown NativeCallback method '%s'", method);
        emit_c_note_suspension(ctx, "dispatchAsync");
        current_this_live = 0;
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_callback_dispatch(%s)", owner), BOOL});
    }
    if (tcp_type(binding->runtime_type))
        return tcp_method(ctx, e, binding);
    if (binding->runtime_type == RT_NATIVE_VIEW) {
        if (e->arguments) fail("NativeView supports only count() and indexed byte access");
        const char *view = emit_c_name("vo_v_", binding->name);
        return (Value){emit_c_format("(int64_t)%s->length", view), INTEGER};
    }
    if (binding->runtime_type == RT_UTF8_DECODER) {
        const char *decoder = emit_c_name("vo_v_", binding->name);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *result = emit_c_format("vo_utf8_result_%d", ++ctx->temporary_id);
        if (equal(e->token.text, "finish")) {
            if (e->arguments) fail("Utf8Decoder.finish expects no arguments");
            fprintf(ctx->output, "    VoUtf8Result %s = vo_utf8_finish(%s);\n", result, decoder);
        } else if (equal(e->token.text, "decode")) {
            Expression *first = e->arguments;
            if (!first || !first->next || !first->next->next || first->next->next->next)
                fail("Utf8Decoder.decode expects a buffer, offset, and length");
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->runtime_type != RT_NATIVE_BUFFER)
                fail("Utf8Decoder.decode requires a strong NativeBuffer local");
            Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
            Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next->next, INTEGER));
            fprintf(ctx->output, "    VoUtf8Result %s = vo_utf8_decode(%s, %s, %s, %s);\n",
                    result, decoder, emit_c_name("vo_v_", buffer->name), offset.code, length.code);
        } else {
            fail("unknown Utf8Decoder method '%s'", e->token.text);
        }
        emit_utf8_error(ctx, e->token, result);
        emit_c_lowering_cleanup_to(ctx, boundary);
        current_this_live = 0;
        if (equal(e->token.text, "finish")) return (Value){"(void)0", VOID};
        return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
    }
    if (binding->runtime_type == RT_CHILD_PROCESS) {
        const char *child = emit_c_name("vo_v_", binding->name);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *result = emit_c_format("vo_child_result_%d", ++ctx->temporary_id);
        Expression *first = e->arguments;
        if (equal(e->token.text, "closeStdin") || equal(e->token.text, "exitCode")) {
            if (first) fail("ChildProcess.%s expects no arguments", e->token.text);
            fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_%s(%s);\n", result,
                    equal(e->token.text, "closeStdin") ? "try_close" : "exit", child);
        } else if (equal(e->token.text, "wait")) {
            if (!first || !first->next || first->next->next)
                fail("ChildProcess.wait expects readiness flags and a timeout");
            if (!result_type) fail("missing built-in StreamReady type");
            Value interests = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first, result_type));
            Value timeout = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
            fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_wait(%s, (int)%s, %s);\n",
                    result, child, interests.code, timeout.code);
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr") ||
                   equal(e->token.text, "writeStdin")) {
            if (!first || !first->next || !first->next->next || first->next->next->next)
                fail("ChildProcess.%s expects a buffer, offset, and length", e->token.text);
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->runtime_type != RT_NATIVE_BUFFER)
                fail("ChildProcess.%s requires a strong NativeBuffer local", e->token.text);
            Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
            Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next->next, INTEGER));
            if (equal(e->token.text, "writeStdin"))
                fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_write(%s, %s, %s, %s);\n",
                        result, child, emit_c_name("vo_v_", buffer->name), offset.code, length.code);
            else
                fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_read(%s, %d, %s, %s, %s);\n",
                        result, child, equal(e->token.text, "readStdout") ? 1 : 2,
                        emit_c_name("vo_v_", buffer->name), offset.code, length.code);
        } else {
            fail("unknown ChildProcess method '%s'", e->token.text);
        }
        emit_c_builtin_process_error(ctx, e->token, token_module(binding->class_name), result);
        Value value;
        if (equal(e->token.text, "closeStdin"))
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s.count != 0)", result), BOOL});
        else if (equal(e->token.text, "exitCode"))
            value = emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){
                emit_c_format("(%s){.present = (uint8_t)%s.present, .value = %s.count}",
                       emit_c_type(NULL_INTEGER), result, result), NULL_INTEGER}), NULL);
        else if (equal(e->token.text, "wait")) {
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s)%s.count", emit_c_type(result_type), result), result_type});
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr"))
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s.present ? -1 : %s.count)", result, result), INTEGER});
        else
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
        emit_c_lowering_cleanup_to(ctx, boundary);
        current_this_live = 0;
        return value;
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
        if (equal(e->token.text, "copyUtf8Z")) {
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
            Token module_name = e->token;
            module_name.text = "native";
            Module *module = module_builtin(module_name);
            Token error_name = {NAME, "NativeStringError", 0, NULL, NULL, module};
            StructType *error = find_struct(error_name);
            if (!error || !error->exception_type)
                fail("missing built-in NativeStringError type");
            fprintf(ctx->output, "    if (%s.reason) %s((%s){vo_string_literal(%s.reason), %s.offset}, %s, %d);\n",
                    result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                    result, result, emit_c_quoted_source_path(e->token.path), e->token.line);
            current_this_live = 0;
            return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), present);
        }
        if (e->arguments || (!equal(e->token.text, "isOpen") && !equal(e->token.text, "close")))
            fail("NativeResource supports only isOpen(), close(), and copyUtf8Z()");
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
        if (equal(e->token.text, "runAsync"))
            return emit_buffer_async(ctx, e, binding, buffer);
        if (equal(e->token.text, "writeUtf8")) {
            Expression *first = e->arguments;
            if (!first || !first->next || !first->next->next || first->next->next->next)
                fail("NativeBuffer.writeUtf8 expects text, source offset, and buffer offset");
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            Value text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first, TEXT));
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
            Value destination = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next->next, INTEGER));
            const char *result = emit_c_format("vo_utf8_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoUtf8Result %s = vo_utf8_encode(%s, %s, %s, %s);\n",
                    result, buffer, text.code, source.code, destination.code);
            emit_utf8_error(ctx, e->token, result);
            Value count = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
            emit_c_lowering_cleanup_to(ctx, boundary);
            current_this_live = 0;
            return count;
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
