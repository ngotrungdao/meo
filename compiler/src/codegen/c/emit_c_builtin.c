#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

Value emit_c_builtin_file(EmitCContext *ctx, Expression *call, Function *function) {
    int writing = function->builtin_file == BUILTIN_FILE_WRITE;
    int creating = function->builtin_file == BUILTIN_FILE_CREATE;
    int truncating = function->builtin_file == BUILTIN_FILE_TRUNCATE;
    int information = function->builtin_file == BUILTIN_FILE_INFO;
    int create_directory = function->builtin_file == BUILTIN_DIRECTORY_CREATE;
    int list_directory = function->builtin_file == BUILTIN_DIRECTORY_LIST;
    int remove_file = function->builtin_file == BUILTIN_FILE_REMOVE;
    int remove_directory = function->builtin_file == BUILTIN_DIRECTORY_REMOVE;
    int rename_path = function->builtin_file == BUILTIN_PATH_RENAME;
    int read_text_all = function->builtin_file == BUILTIN_FILE_READ_TEXT_ALL;
    int read_text = function->builtin_file == BUILTIN_FILE_READ_TEXT || read_text_all;
    int write_text = function->builtin_file == BUILTIN_FILE_WRITE_TEXT;
    int save_text = function->builtin_file == BUILTIN_FILE_SAVE_TEXT;
    CallArgument *arguments = emit_c_bind_call_arguments(call->arguments, function,
                                                  creating || information || create_directory || remove_file || remove_directory || read_text_all ? 1 :
                                                  truncating || rename_path || read_text || write_text || save_text ? 2 : writing || list_directory ? 4 : 3);
    if (call->weak_access)
        fail("filesystem %s must be called directly", function->name.text);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value path = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[0].input, TEXT));
    const char *result = emit_c_format("vo_file_result_%d", ++ctx->temporary_id);
    if (read_text) {
        Value max_bytes = read_text_all ? (Value){"INT64_MAX", INTEGER} :
                                          emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[1].input, INTEGER));
        fprintf(ctx->output, "    VoFileTextResult %s_text = vo_file_read_text(%s, %s);\n",
                result, path.code, max_bytes.code);
        fprintf(ctx->output, "    VoFileResult %s = %s_text.file;\n", result, result);
    } else if (write_text || save_text) {
        Value text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[1].input, TEXT));
        fprintf(ctx->output, "    VoFileResult %s = vo_file_%s_text(%s, %s);\n",
                result, save_text ? "save" : "write", path.code, text.code);
    } else if (remove_file || remove_directory) {
        fprintf(ctx->output, "    VoFileResult %s = vo_path_remove(%s, %d);\n",
                result, path.code, remove_directory);
    } else if (rename_path) {
        Value destination = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[1].input, TEXT));
        fprintf(ctx->output, "    VoFileResult %s = vo_path_rename(%s, %s);\n",
                result, path.code, destination.code);
    } else if (creating || information || create_directory) {
        fprintf(ctx->output, "    VoFileResult %s = vo_%s(%s);\n", result,
                information ? "file_info" : create_directory ? "directory_create" : "file_create", path.code);
    } else if (truncating) {
        Value length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[1].input, INTEGER));
        fprintf(ctx->output, "    VoFileResult %s = vo_file_truncate(%s, %s);\n",
                result, path.code, length.code);
    } else if (list_directory) {
        Expression *input = arguments[1].input;
        Binding *list = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
        if (!list || list->type != OBJECT || list->list_type != value_list_type(TEXT))
            fail("filesystem listDirectory requires a strong local List<string>");
        Value max_entries = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[2].input, INTEGER));
        Value max_bytes = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[3].input, INTEGER));
        fprintf(ctx->output, "    VoFileResult %s = vo_directory_list(%s, %s, %s, %s);\n",
                result, path.code, emit_c_name("vo_v_", list->name), max_entries.code, max_bytes.code);
    } else {
        Expression *input = arguments[1].input;
        Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
        if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
            fail("filesystem %s requires a strong NativeBuffer local", function->name.text);
        Value length = {0};
        if (writing)
            length = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[2].input, INTEGER));
        Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[writing ? 3 : 2].input, INTEGER));
        fprintf(ctx->output, "    VoFileResult %s = vo_file_%s_at(%s, %s, %s%s%s);\n",
                result, writing ? "write" : "read", path.code, emit_c_name("vo_v_", buffer->name),
                writing ? length.code : "", writing ? ", " : "", offset.code);
    }
    Token name = {NAME, "FileError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing filesystem FileError type");
    fprintf(ctx->output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "(int64_t)%s.code, (uint8_t)%s.close_failed, (int64_t)%s.close_code}, %s, %d);\n",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type), result,
            result, result, result, emit_c_quoted_source_path(call->token.path), call->token.line);
    Value value;
    if (read_text) {
        emit_c_lowering_cleanup_to(ctx, boundary);
        ctx->this_live = 0;
        return emit_c_lowering_owned_result(ctx, emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s_text.text", result), TEXT}), NULL);
    } else if (information) {
        StructType *info = struct_for_type(function->type);
        value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s){.%s = (uint8_t)%s.exists, .%s = %s.kind, .%s = %s.size}",
                                           emit_c_type(info->type), emit_c_name("vo_field_", "v_exists"), result,
                                           emit_c_name("vo_field_", "v_kind"), result,
                                           emit_c_name("vo_field_", "v_size"), result), info->type});
    } else {
        value = creating || truncating || create_directory || list_directory ||
                remove_file || remove_directory || rename_path || write_text || save_text ? (Value){"(void)0", VOID} :
                emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
    return value;
}

Value emit_c_builtin_console(EmitCContext *ctx, Expression *call, Function *function) {
    int writing = function->builtin_console != BUILTIN_CONSOLE_READ_LINE;
    CallArgument *arguments = emit_c_bind_call_arguments(call->arguments, function, writing ? 1 : 0);
    if (call->weak_access)
        fail("console %s must be called directly", function->name.text);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *result = emit_c_format("vo_console_result_%d", ++ctx->temporary_id);
    if (writing) {
        Value text = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[0].input, TEXT));
        fprintf(ctx->output, "    VoConsoleResult %s = vo_console_write(%s, %d);\n", result, text.code,
                function->builtin_console == BUILTIN_CONSOLE_WRITE_ERROR);
    } else {
        fprintf(ctx->output, "    VoConsoleResult %s = vo_console_read_line();\n", result);
    }
    Token name = {NAME, "ConsoleError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ConsoleError type");
    fprintf(ctx->output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code, %s.offset}, %s, %d);\n",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            result, result, result, emit_c_quoted_source_path(call->token.path), call->token.line);
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
    if (writing)
        return (Value){"(void)0", VOID};
    return emit_c_lowering_owned_result(ctx, emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("(%s){.present = (uint8_t)!%s.eof, .value = %s.text}",
               emit_c_type(NULL_TEXT), result, result), NULL_TEXT
    }), NULL);
}

Value emit_c_builtin_process(EmitCContext *ctx, Expression *call, Function *function) {
    int indexed = function->builtin_process == BUILTIN_PROCESS_ARGUMENT_AT;
    int setting = function->builtin_process == BUILTIN_PROCESS_SET_EXIT_CODE;
    CallArgument *arguments = emit_c_bind_call_arguments(call->arguments, function, indexed || setting ? 1 : 0);
    if (call->weak_access)
        fail("process %s must be called directly", function->name.text);
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *result = emit_c_format("vo_process_result_%d", ++ctx->temporary_id);
    if (indexed || setting) {
        Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, arguments[0].input, INTEGER));
        fprintf(ctx->output, "    VoProcessResult %s = %s(%s);\n", result,
                setting ? "vo_process_set_exit_code" : "vo_process_argument", index.code);
    } else {
        fprintf(ctx->output, "    VoProcessResult %s = vo_process_count();\n", result);
    }
    Token name = {NAME, "ProcessError", 0, NULL, NULL, token_module(function->name)};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ProcessError type");
    fprintf(ctx->output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code}, %s, %d);\n",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            result, result, emit_c_quoted_source_path(call->token.path), call->token.line);
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
    if (setting)
        return (Value){"(void)0", VOID};
    if (!indexed)
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s.count", result), INTEGER});
    return emit_c_lowering_owned_result(ctx, emit_c_lowering_temporary(ctx, (Value){
        emit_c_format("(%s){.present = (uint8_t)%s.present, .value = %s.text}",
               emit_c_type(NULL_TEXT), result, result), NULL_TEXT
    }), NULL);
}

void emit_c_builtin_process_error(EmitCContext *ctx, Token token, Module *module, const char *result) {
    Token name = {NAME, "ProcessError", 0, NULL, NULL, module};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ProcessError type");
    fprintf(ctx->output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), "
                    "%s.code}, %s, %d);\n",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            result, result, emit_c_quoted_source_path(token.path), token.line);
}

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
        const char *resource = emit_c_name("vo_v_", e->left->token.text);
        if (equal(e->token.text, "copyUtf8Z")) {
            if (!e->unsafe_context)
                fail("NativeResource.copyUtf8Z requires an unsafe block");
            if (!e->arguments || e->arguments->next || e->arguments->argument_label)
                fail("NativeResource.copyUtf8Z expects one positional bound");
            Value bound = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->arguments, INTEGER));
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
            return (Value){emit_c_format("(%s->handle != NULL)", resource), BOOL};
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
