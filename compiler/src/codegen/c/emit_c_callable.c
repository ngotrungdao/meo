#include "compiler.h"
#include "emit_c_callable.h"
#include "emit_c_lowering.h"
#include "emit_c_values.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"

struct CallableWrapper {
    StructType *callable;
    Function *function;
    struct CallableWrapper *next;
};

const char *emit_c_function_name(Function *function) {
    if (function->external)
        return function->name.text;
    if (function->specialization_id)
        return emit_c_format("vo_generic_%u", function->specialization_id);
    if (function->struct_owner)
        return emit_c_format("%s_%s", emit_c_symbol("vo_sm_", function->struct_owner->name),
                      emit_c_name("method_", function->name.text));
    if (function->owner)
        return emit_c_format("%s_%s", emit_c_symbol("vo_m_", function->owner->name),
                      emit_c_name("method_", function->name.text));
    return emit_c_format("%s_%u", emit_c_symbol("vo_f_", function->name), parameter_count(function));
}

int emit_c_callable_matches_function(StructType *callable, Function *function) {
    if (callable->callable_result != function->type ||
        (function->type == WEAK && callable->callable_result_class != function->result_class))
        return 0;
    CallableParameter *signature = callable->callable_parameters;
    Binding *parameter = function->parameters;
    for (; signature && parameter; signature = signature->next, parameter = parameter->next) {
        if (parameter->named_parameter || signature->type != parameter->type)
            return 0;
        if (signature->type == WEAK && signature->class_type != parameter->class_type)
            return 0;
    }
    return !signature && !parameter;
}

static const char *callable_wrapper_name(StructType *callable, Function *function) {
    return emit_c_name("vo_callable_", emit_c_format("%s_%s", emit_c_symbol("", callable->name),
                                         emit_c_function_name(function)));
}

const char *emit_c_register_callable_wrapper(CallableWrapper **wrappers, StructType *callable, Function *function) {
    if (function->builtin_file == BUILTIN_FILE_READ_TEXT_ASYNC ||
        function->builtin_file == BUILTIN_FILE_READ_TEXT_ASYNC_ALL)
        fail("readTextAsync must be called directly");
    if (function->builtin_file && (vo4_disabled_features & VO4_DISABLE_FILESYSTEM_CALLABLES)) {
        locate(function->name);
        fail("filesystem functions are not supported as callables on Linux yet");
    }
    for (CallableWrapper *wrapper = *wrappers; wrapper; wrapper = wrapper->next)
        if (wrapper->callable == callable && wrapper->function == function)
            return callable_wrapper_name(callable, function);
    CallableWrapper *wrapper = allocate(sizeof(*wrapper));
    wrapper->callable = callable;
    wrapper->function = function;
    wrapper->next = *wrappers;
    *wrappers = wrapper;
    return callable_wrapper_name(callable, function);
}

void emit_c_callable_wrappers(FILE *output, CallableWrapper *wrappers) {
    for (CallableWrapper *wrapper = wrappers; wrapper; wrapper = wrapper->next) {
        StructType *callable = wrapper->callable;
        Function *function = wrapper->function;
        fprintf(output, "static %s %s(VoWeakControl *vo_context",
                emit_c_type(callable->callable_result),
                callable_wrapper_name(callable, function));
        unsigned index = 0;
        for (CallableParameter *parameter = callable->callable_parameters;
             parameter; parameter = parameter->next)
            fprintf(output, ", %s vo_callable_arg_%u", emit_c_type(parameter->type), index++);
        fputs(") {\n    (void)vo_context;\n", output);
        if (function->builtin_file) {
            int operation = function->builtin_file;
            int read_text = operation == BUILTIN_FILE_READ_TEXT || operation == BUILTIN_FILE_READ_TEXT_ALL;
            Token name = {NAME, "FileError", 0, NULL, NULL, token_module(function->name)};
            StructType *error = find_struct(name);
            if (!error || !error->exception_type)
                fail("missing filesystem FileError type");
            if (read_text) {
                fprintf(output, "    VoFileTextResult text = vo_file_read_text(vo_callable_arg_0, %s);\n"
                                "    VoFileResult result = text.file;\n",
                        operation == BUILTIN_FILE_READ_TEXT_ALL ? "INT64_MAX" : "vo_callable_arg_1");
            } else {
                const char *expression;
                switch (operation) {
                    case BUILTIN_FILE_CREATE: expression = "vo_file_create(vo_callable_arg_0)"; break;
                    case BUILTIN_FILE_TRUNCATE: expression = "vo_file_truncate(vo_callable_arg_0, vo_callable_arg_1)"; break;
                    case BUILTIN_FILE_INFO: expression = "vo_file_info(vo_callable_arg_0)"; break;
                    case BUILTIN_DIRECTORY_CREATE: expression = "vo_directory_create(vo_callable_arg_0)"; break;
                    case BUILTIN_FILE_REMOVE: expression = "vo_path_remove(vo_callable_arg_0, 0)"; break;
                    case BUILTIN_DIRECTORY_REMOVE: expression = "vo_path_remove(vo_callable_arg_0, 1)"; break;
                    case BUILTIN_PATH_RENAME: expression = "vo_path_rename(vo_callable_arg_0, vo_callable_arg_1)"; break;
                    case BUILTIN_FILE_WRITE_TEXT: expression = "vo_file_write_text(vo_callable_arg_0, vo_callable_arg_1)"; break;
                    case BUILTIN_FILE_SAVE_TEXT: expression = "vo_file_save_text(vo_callable_arg_0, vo_callable_arg_1)"; break;
                    default: fail("filesystem '%s' cannot be used as a callable", function->name.text);
                }
                fprintf(output, "    VoFileResult result = %s;\n", expression);
            }
            fprintf(output, "    if (result.operation) %s((%s){vo_string_literal(result.operation), "
                            "(int64_t)result.code, (uint8_t)result.close_failed, (int64_t)result.close_code}, %s, %d);\n",
                    emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                    emit_c_quoted_source_path(function->name.path), function->name.line);
            if (read_text)
                fputs("    return text.text;\n}\n\n", output);
            else if (operation == BUILTIN_FILE_INFO) {
                StructType *info = struct_for_type(function->type);
                fprintf(output, "    return (%s){.%s = (uint8_t)result.exists, .%s = result.kind, .%s = result.size};\n}\n\n",
                        emit_c_type(info->type), emit_c_name("vo_field_", "v_exists"),
                        emit_c_name("vo_field_", "v_kind"), emit_c_name("vo_field_", "v_size"));
            } else
                fputs("    return;\n}\n\n", output);
            continue;
        }
        if (function->builtin_console) {
            int writing = function->builtin_console != BUILTIN_CONSOLE_READ_LINE;
            Token name = {NAME, "ConsoleError", 0, NULL, NULL, token_module(function->name)};
            StructType *error = find_struct(name);
            if (!error || !error->exception_type)
                fail("missing built-in ConsoleError type");
            if (writing)
                fprintf(output, "    VoConsoleResult result = vo_console_write(vo_callable_arg_0, %d);\n",
                        function->builtin_console == BUILTIN_CONSOLE_WRITE_ERROR);
            else
                fputs("    VoConsoleResult result = vo_console_read_line();\n", output);
            fprintf(output, "    if (result.operation) %s((%s){vo_string_literal(result.operation), "
                            "result.code, result.offset}, %s, %d);\n",
                    emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                    emit_c_quoted_source_path(function->name.path), function->name.line);
            if (writing)
                fputs("    return;\n}\n\n", output);
            else
                fprintf(output, "    return (%s){.present = (uint8_t)!result.eof, .value = result.text};\n}\n\n",
                        emit_c_type(NULL_TEXT));
            continue;
        }
        if (function->builtin_process) {
            int indexed = function->builtin_process == BUILTIN_PROCESS_ARGUMENT_AT;
            int setting = function->builtin_process == BUILTIN_PROCESS_SET_EXIT_CODE;
            Token name = {NAME, "ProcessError", 0, NULL, NULL, token_module(function->name)};
            StructType *error = find_struct(name);
            if (!error || !error->exception_type)
                fail("missing built-in ProcessError type");
            fprintf(output, "    VoProcessResult result = %s;\n",
                    setting ? "vo_process_set_exit_code(vo_callable_arg_0)" :
                    indexed ? "vo_process_argument(vo_callable_arg_0)" : "vo_process_count()");
            fprintf(output, "    if (result.operation) %s((%s){vo_string_literal(result.operation), "
                            "result.code}, %s, %d);\n",
                    emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
                    emit_c_quoted_source_path(function->name.path), function->name.line);
            if (setting)
                fputs("    return;\n}\n\n", output);
            else if (indexed)
                fprintf(output, "    return (%s){.present = (uint8_t)result.present, .value = result.text};\n}\n\n",
                        emit_c_type(NULL_TEXT));
            else
                fputs("    return result.count;\n}\n\n", output);
            continue;
        }
        fputs("    ", output);
        if (callable->callable_result != VOID)
            fputs("return ", output);
        int bound = function->owner && !function->static_method;
        fprintf(output, "%s(", bound && function->virtual_root ?
                emit_c_dispatch_name(function->virtual_root) : emit_c_function_name(function));
        if (bound)
            fputs("vo_context", output);
        for (index = 0; index < parameter_count(function); index++)
            fprintf(output, "%svo_callable_arg_%u", (index || bound) ? ", " : "", index);
        fputs(");\n}\n\n", output);
    }
}

const char *emit_c_dispatch_name(Function *root) {
    return emit_c_format("vo_dispatch_%s", emit_c_function_name(root));
}

CallArgument *emit_c_bind_call_arguments(Expression *argument, Function *function, unsigned count) {
    CallArgument *bound = allocate(count * sizeof(*bound));
    unsigned char *seen = allocate(count);
    Binding *positional = function->parameters;
    unsigned position = 0;
    int started_named = 0;
    for (unsigned order = 0; argument; argument = argument->next, order++) {
        Binding *parameter = NULL;
        Expression *input = argument;
        unsigned index = 0;
        if (argument->argument_label) {
            for (Binding *candidate = function->parameters; candidate; candidate = candidate->next, ++index) {
                if (candidate->named_parameter && equal(candidate->name, argument->argument_label)) {
                    parameter = candidate;
                    started_named = 1;
                    break;
                }
            }
        }
        if (!parameter) {
            if (!started_named && positional && !positional->named_parameter) {
                parameter = positional;
                index = position++;
                positional = positional->next;
            } else if (argument->argument_label && (started_named || (positional && positional->named_parameter))) {
                locate(argument->token);
                fail("unknown named argument '%s' to '%s'", argument->argument_label, function->name.text);
            } else if (started_named || (positional && positional->named_parameter)) {
                locate(argument->token);
                fail("expected a named argument to '%s'", function->name.text);
            } else {
                locate(argument->token);
                fail("too many arguments to '%s'", function->name.text);
            }
        }
        if (seen[index]) {
            locate(argument->token);
            fail("duplicate argument '%s' to '%s'", parameter->name, function->name.text);
        }
        if (parameter->named_parameter)
            input = argument->named_value;
        seen[index] = 1;
        bound[order] = (CallArgument){input, parameter, index};
    }
    unsigned index = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
        if (!seen[index]) {
            if (parameter->named_parameter)
                fail("missing named argument '%s' to '%s'", parameter->name, function->name.text);
            fail("too few arguments to '%s'", function->name.text);
        }
    }
    return bound;
}

Function *emit_c_function_for_callable(Token name, StructType *callable) {
    Function *match = NULL;
    for (Function *function = functions; function; function = function->next) {
        if (function->specialization_id ||
            token_module(function->name) != token_module(name) ||
            !equal(function->name.text, name.text) ||
            !emit_c_callable_matches_function(callable, function))
            continue;
        if (match)
            fail("function reference '%s' is ambiguous for callable '%s'",
                 name.text, callable->name.text);
        match = function;
    }
    if (match)
        require_visible(name, match->exported);
    if (match && match->external)
        fail("external function '%s' cannot be used as a callable value", name.text);
    return match;
}

Value emit_c_lower_callable_call(EmitCContext *ctx, Expression *e, StructType *callable,
                                 Binding *binding) {
    emit_c_note_callable_call(ctx, callable, e);
    Value weak_result = callable->callable_result == WEAK ?
                        emit_c_lowering_weak_result_temporary(ctx) : (Value){0};
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    Value target = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, callable->type));
    const char *arguments = "";
    CallableParameter *parameter = callable->callable_parameters;
    Expression *argument = e->arguments;
    unsigned index = 0;
    for (; parameter && argument; parameter = parameter->next, argument = argument->next, index++) {
        if (argument->argument_label)
            fail("callable arguments do not have names");
        Value value;
        if (parameter->type == WEAK) {
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, argument, parameter->class_type, LIST_NONE), WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
        } else {
            Value staged = emit_c_lowering_expect(ctx, argument, parameter->type);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(staged, parameter->type, 0), parameter->type});
        }
        arguments = emit_c_format("%s%s%s", arguments, index ? ", " : "", value.code);
    }
    if (parameter || argument)
        fail("callable argument count does not match '%s'", callable->name.text);

    Type result_type = callable->callable_result;
    int may_skip = !binding || !binding->closure_owner || e->weak_access;
    int nullable_result = result_type != VOID && result_type != WEAK && may_skip;
    if (nullable_result && !nullable_type(base_value_type(result_type)))
        fail("weak callable result type '%s' cannot be represented as nullable",
             type_name(result_type));
    const char *invoke = emit_c_format("%s.invoke(%s.target%s%s)", target.code,
                                target.code, *arguments ? ", " : "", arguments);
    if (result_type == VOID) {
        if (may_skip)
            fprintf(ctx->output, "    if (%s.invoke && (!%s.target || vo_weak_target(%s.target))) %s;\n",
                    target.code, target.code, target.code, invoke);
        else
            fprintf(ctx->output, "    %s;\n", invoke);
        emit_c_lowering_cleanup_to(ctx, boundary);
        ctx->this_live = 0;
        return (Value){"(void)0", VOID};
    }

    const char *storage = result_type == WEAK ? weak_result.code :
                          emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s){0}", emit_c_type(result_type)),
                                            result_type}).code;
    const char *present = emit_c_lowering_temporary(ctx, (Value){"0", BOOL}).code;
    if (may_skip) {
        fprintf(ctx->output, "    if (%s.invoke && (!%s.target || vo_weak_target(%s.target))) {\n"
                        "        %s = %s;\n        %s = 1;\n    }\n",
                target.code, target.code, target.code, storage, invoke, present);
    } else {
        fprintf(ctx->output, "    %s = %s;\n    %s = 1;\n", storage, invoke, present);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    if (result_type == WEAK) {
        ctx->this_live = 0;
        return weak_result;
    }
    Value result = emit_c_lowering_owned_result(ctx, (Value){storage, result_type},
                                nullable_result ? present : NULL);
    ctx->this_live = 0;
    return result;
}

