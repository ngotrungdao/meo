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

Value emit_c_builtin_receiver(EmitCContext *ctx, Expression *e, Binding *binding) {
    if (binding->list_type == LIST_NATIVE_VIEW) {
        const char *view = emit_c_name("vo_v_", binding->name);
        if (e->kind == METHOD) {
            if (!equal(e->token.text, "count") || e->arguments)
                fail("NativeView supports only count() and indexed byte access");
            return (Value){emit_c_format("(int64_t)%s->length", view), INTEGER};
        }
        Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->right, INTEGER));
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("vo_native_view_get(%s, %s)", view, index.code), INTEGER});
    }
    if (binding->list_type == LIST_UTF8_DECODER) {
        const char *decoder = emit_c_name("vo_v_", binding->name);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *result = emit_c_format("vo_utf8_result_%d", ++ctx->temporary_id);
        if (equal(e->token.text, "finish")) {
            if (e->arguments) fail("Utf8Decoder.finish expects no arguments");
            fprintf(ctx->output, "    VoUtf8Result %s = vo_utf8_finish(%s);\n", result, decoder);
        } else if (equal(e->token.text, "decode")) {
            Expression *first = e->arguments;
            if (!first || !first->next || !first->next->next || first->next->next->next ||
                first->argument_label || first->next->argument_label || first->next->next->argument_label)
                fail("Utf8Decoder.decode expects a buffer, offset, and length");
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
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
        ctx->this_live = 0;
        if (equal(e->token.text, "finish")) return (Value){"(void)0", VOID};
        return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
    }
    if (binding->list_type == LIST_CHILD_PROCESS) {
        const char *child = emit_c_name("vo_v_", binding->name);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *result = emit_c_format("vo_child_result_%d", ++ctx->temporary_id);
        Expression *first = e->arguments;
        if (equal(e->token.text, "closeStdin") || equal(e->token.text, "exitCode")) {
            if (first) fail("ChildProcess.%s expects no arguments", e->token.text);
            fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_%s(%s);\n", result,
                    equal(e->token.text, "closeStdin") ? "try_close" : "exit", child);
        } else if (equal(e->token.text, "wait")) {
            if (!first || !first->next || first->next->next || first->argument_label || first->next->argument_label)
                fail("ChildProcess.wait expects readiness flags and a timeout");
            Token ready_name = binding->class_name;
            ready_name.text = "StreamReady";
            StructType *ready = find_struct(ready_name);
            if (!ready || !ready->flags_type) fail("missing built-in StreamReady type");
            Value interests = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first, ready->type));
            Value timeout = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, first->next, INTEGER));
            fprintf(ctx->output, "    VoProcessResult %s = vo_child_stream_wait(%s, (int)%s, %s);\n",
                    result, child, interests.code, timeout.code);
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr") ||
                   equal(e->token.text, "writeStdin")) {
            if (!first || !first->next || !first->next->next || first->next->next->next ||
                first->argument_label || first->next->argument_label || first->next->next->argument_label)
                fail("ChildProcess.%s expects a buffer, offset, and length", e->token.text);
            Binding *buffer = first->kind == VARIABLE ? find_local(first->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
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
            Token ready_name = binding->class_name;
            ready_name.text = "StreamReady";
            StructType *ready = find_struct(ready_name);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s)%s.count", emit_c_type(ready->type), result), ready->type});
        } else if (equal(e->token.text, "readStdout") || equal(e->token.text, "readStderr"))
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s.present ? -1 : %s.count)", result, result), INTEGER});
        else
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
        emit_c_lowering_cleanup_to(ctx, boundary);
        ctx->this_live = 0;
        return value;
    }
    if (binding->list_type == LIST_NATIVE_RESOURCE) {
        const char *resource;
        const char *slot = NULL;
        if (binding->native_resource_contract.text) {
            const char *parent;
            binding = emit_c_resource_field(ctx, e->left, &parent, &slot);
            resource = emit_c_format("((VoNativeResource *)%s)", slot);
        } else {
            resource = emit_c_name("vo_v_", e->left->token.text);
        }
        if (equal(e->token.text, "copyUtf8Z")) {
            if (!e->unsafe_context)
                fail("NativeResource.copyUtf8Z requires an unsafe block");
            if (!e->arguments || e->arguments->next || e->arguments->argument_label)
                fail("NativeResource.copyUtf8Z expects one positional bound");
            Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
            if (slot)
                fprintf(ctx->output, "    if (!%s) { fputs(\"VO4 native resource is closed\\n\", stderr); vo_cleanup_and_exit(); }\n", slot);
            const char *result = emit_c_format("vo_native_string_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoNativeStringResult %s = vo_native_copy_utf8z(%s, %s);\n",
                    result, resource, bound.code);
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
            ctx->this_live = 0;
            return emit_c_lowering_text_temporary(ctx, emit_c_format("%s.text", result), NULL);
        }
        if (e->arguments || (!equal(e->token.text, "isOpen") && !equal(e->token.text, "close")))
            fail("NativeResource supports only isOpen(), close(), and copyUtf8Z()");
        if (equal(e->token.text, "isOpen"))
            return (Value){slot ? emit_c_format("(%s && %s->handle != NULL)", slot, resource) :
                                  emit_c_format("(%s->handle != NULL)", resource), BOOL};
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
    if (binding->list_type == LIST_NATIVE_BUFFER) {
        const char *buffer = emit_c_name("vo_v_", e->left->token.text);
        if (e->kind == METHOD) {
            if (equal(e->token.text, "writeUtf8")) {
                Expression *first = e->arguments;
                if (!first || !first->next || !first->next->next || first->next->next->next ||
                    first->argument_label || first->next->argument_label || first->next->next->argument_label)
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
                ctx->this_live = 0;
                return count;
            }
            if (equal(e->token.text, "resize")) {
                if (!e->arguments || e->arguments->next || e->arguments->argument_label)
                    fail("NativeBuffer.resize expects one positional size");
                Value size = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
                fprintf(ctx->output, "    vo_native_buffer_resize(%s, %s);\n", buffer, size.code);
                return (Value){"(void)0", VOID};
            }
            if (!equal(e->token.text, "count") || e->arguments)
                fail("NativeBuffer supports only count(), resize(), and indexed byte access");
            return (Value){emit_c_format("(int64_t)%s->length", buffer), INTEGER};
        }
        Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->right, INTEGER));
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_native_buffer_get(%s, %s)", buffer, index.code), INTEGER});
    }
    fail("invalid built-in receiver type");
    return (Value){0};
}
