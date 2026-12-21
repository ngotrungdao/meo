#include "emit_c_builtin.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static void emit_error(FILE *output, Token token, Module *module, const char *result, int console) {
    const char *name = console ? "ConsoleError" : "ProcessError";
    StructType *error = find_struct((Token){NAME, name, 0, NULL, NULL, module});
    if (!error || !error->exception_type)
        fail("missing built-in %s type", name);
    fprintf(output, "    if (%s.operation) %s((%s){vo_string_literal(%s.operation), %s.code",
            result, emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type), result, result);
    if (console)
        fprintf(output, ", %s.offset", result);
    fprintf(output, "}, %s, %d);\n", emit_c_quoted_source_path(token.path), token.line);
}

void emit_c_builtin_process_error(FILE *output, Token token, Module *module, const char *result) {
    emit_error(output, token, module, result, 0);
}

/* Arguments are already evaluated. The ordinary caller owns any returned text. */
const char *emit_c_basic_primitive(FILE *output, Function *function, Token token,
                                   const char *result, const char *arguments) {
    static const char *const targets[] = {
        [BUILTIN_CONSOLE_READ_LINE] = "vo_console_read_line",
        [BUILTIN_CONSOLE_WRITE] = "vo_console_write",
        [BUILTIN_PROCESS_ARGUMENT_COUNT] = "vo_process_count",
        [BUILTIN_PROCESS_ARGUMENT_AT] = "vo_process_argument",
        [BUILTIN_PROCESS_SET_EXIT_CODE] = "vo_process_set_exit_code",
    };
    int op = function->basic_primitive;
    const char *runtime = targets[op];
    if (op == BUILTIN_PROCESS_SET_EXIT_CODE)
        return emit_c_format("%s(%s)", runtime, arguments);
    int console = is_console_primitive(op);
    fprintf(output, "    %s %s = %s(%s);\n", console ? "VoConsoleResult" : "VoProcessResult",
            result, runtime, arguments);
    emit_error(output, token, token_module(function->name), result, console);
    if (function->type == VOID) return "(void)0";
    if (function->type == INTEGER) return emit_c_format("%s.count", result);
    return emit_c_format("(%s){.present = (uint8_t)%s%s.%s, .value = %s.text}",
                         emit_c_type(NULL_TEXT), console ? "!" : "", result,
                         console ? "eof" : "present", result);
}
