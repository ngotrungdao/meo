#include "compiler.h"
#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

Value emit_c_builtin_file(EmitCContext *ctx, Expression *call, Function *function) {
    if ((vo4_disabled_features & VO4_PARTIAL_LINUX_FILESYSTEM) &&
        function->builtin_file != BUILTIN_FILE_READ &&
        function->builtin_file != BUILTIN_FILE_READ_TEXT &&
        function->builtin_file != BUILTIN_FILE_READ_TEXT_ALL &&
        function->builtin_file != BUILTIN_FILE_WRITE &&
        function->builtin_file != BUILTIN_FILE_WRITE_TEXT &&
        function->builtin_file != BUILTIN_FILE_CREATE &&
        function->builtin_file != BUILTIN_FILE_TRUNCATE &&
        function->builtin_file != BUILTIN_FILE_INFO) {
        locate(call->token);
        fail("filesystem.%s is not supported on Linux yet", function->name.text);
    }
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
