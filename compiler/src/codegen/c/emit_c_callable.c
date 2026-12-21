#include "compiler.h"
#include "emit_c_callable.h"
#include "emit_c_builtin.h"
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
    if (function->generic_instance)
        return emit_c_format("vo_generic_%u", function->generic_instance->id);
    if (function->struct_owner)
        return emit_c_format("%s_%s", emit_c_symbol("vo_sm_", function->struct_owner->name),
                      emit_c_name("method_", function->name.text));
    if (function->owner)
        return emit_c_format("%s_%s", emit_c_symbol("vo_m_", function->owner->name),
                      emit_c_name("method_", function->name.text));
    return emit_c_format("%s_%u", emit_c_symbol("vo_f_", function->name), parameter_count(function));
}

static const char *callable_wrapper_name(StructType *callable, Function *function) {
    return emit_c_name("vo_callable_", emit_c_format("%s_%s", emit_c_symbol("", callable->name),
                                         emit_c_function_name(function)));
}

const char *emit_c_register_callable_wrapper(CallableWrapper **wrappers, StructType *callable, Function *function) {
    if (file_operation_suspends(function->builtin_file))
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
                    default:
                        fail("filesystem '%s' cannot be used as a callable", function->name.text);
                        continue;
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
        if (function->basic_primitive) {
            const char *arguments = "";
            for (unsigned i = 0; i < index; ++i)
                arguments = emit_c_format("%s%svo_callable_arg_%u", arguments, i ? ", " : "", i);
            const char *value = emit_c_basic_primitive(output, function, function->name, "result", arguments);
            fprintf(output, "    %s%s;\n}\n\n", function->type == VOID ? "" : "return ", value);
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
    int may_skip = callable_may_skip(e, binding);
    int nullable_result = result_type != VOID && result_type != WEAK && may_skip;
    if (nullable_result && !nullable_type(base_value_type(result_type)))
        fail("weak callable result type '%s' cannot be represented as nullable",
             type_name(result_type));
    /* A skipped nullable call already has zeroed (absent) storage. Only
       a plain value needs a separate presence bit. Test the target once,
       before invocation and before releasing argument temporaries. */
    const char *storage = NULL;
    if (result_type == WEAK)
        storage = weak_result.code;
    else if (result_type != VOID)
        storage = emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("(%s){0}", emit_c_type(result_type)), result_type
        }).code;

    const char *present = NULL;
    if (may_skip) {
        const char *live = emit_c_format("%s.invoke && (!%s.target || vo_weak_target(%s.target))",
                                         target.code, target.code, target.code);
        if (nullable_result && !has_nullable_storage(result_type)) {
            present = emit_c_lowering_temporary(ctx, (Value){live, BOOL}).code;
            live = present;
        }
        fprintf(ctx->output, "    if (%s) ", live);
    } else {
        fputs("    ", ctx->output);
    }
    if (storage) fprintf(ctx->output, "%s = ", storage);
    fprintf(ctx->output, "%s.invoke(%s.target%s%s);\n", target.code, target.code,
            *arguments ? ", " : "", arguments);
    emit_c_lowering_cleanup_to(ctx, boundary);
    current_this_live = 0;
    if (result_type == VOID) return (Value){"(void)0", VOID};
    if (result_type == WEAK) return weak_result;
    return emit_c_lowering_owned_result(ctx, (Value){storage, result_type}, present);
}
