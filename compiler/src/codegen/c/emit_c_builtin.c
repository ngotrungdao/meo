#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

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
