#include "emit_c_functions.h"
#include "emit_c_dispatch.h"
#include "emit_c_names.h"
#include "emit_c_statements.h"
#include "emit_c_statics.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static void lower_function(EmitCContext *ctx, Function *function) {
    int returned;
    int constructing = function->owner && function == function->owner->constructor;
    Statement *body = function->body;
    if (function->native_result_release.text &&
        (function->owner || function->struct_owner || function->c_export))
        fail("NativeResource returns currently require an internal top-level function");
    reset_bindings();
    ctx->active_exception_context = NULL;
    ctx->catch_depth = 0;
    ctx->finally_depth = 0;
    current_class = function->owner;
    current_struct = function->struct_owner;
    ctx->current_function = function;
    ctx->this_live = function->owner && !constructing && !function->static_method;
    emit_c_signature(ctx->output, function);
    fputs(" {\n", ctx->output);
    if (emit_c_is_entry(function)) {
        for (Function *candidate = functions; candidate; candidate = candidate->next)
            if (candidate->builtin_process) {
                fputs("#ifdef __linux__\n    vo_process_init(vo_argc, vo_argv);\n#endif\n", ctx->output);
                break;
            }
        fputs("    if (atexit(vo_cleanup_statics) != 0) {\n"
              "        fputs(\"VO4 could not register static cleanup\\n\", stderr);\n"
              "        vo_cleanup_and_exit();\n"
              "    }\n", ctx->output);
    }
    fputs(
          "    VoOwner *vo_function_scope = vo_owners;\n"
          "    VoExceptionFrame vo_function_exception;\n"
          "    vo_exception_frame_push(&vo_function_exception, vo_function_scope);\n"
          "    if (setjmp(vo_function_exception.target) != 0) {\n"
          "        vo_exception_frame_pop(&vo_function_exception);\n"
          "        vo_exception_forward();\n"
          "        abort();\n"
          "    }\n", ctx->output);
    if (function->type == WEAK) {
        /* A finally exception can longjmp to a catch in this same function. */
        fputs("    VoWeakControl *volatile vo_return_weak = NULL;\n", ctx->output);
        emit_c_lowering_track_weak(ctx, "vo_return_weak");
    }
    if (function->native_result_release.text) {
        Function *release = emit_c_resource_contract(ctx, function->native_result_release);
        const char *callback = emit_c_resource_callback(release);
        int status = release->parameters->native_release_nonzero;
        fprintf(ctx->output, "    VoOwner vo_pending_resource_owner;\n"
                "    (void)vo_native_resource_new_status(&vo_pending_resource_owner, %s, %s);\n",
                status ? "NULL" : callback, status ? callback : "NULL");
    }
    if (function->closure_invoke) {
        const char *environment = "vo_closure_environment";
        const char *type = emit_c_symbol("vo_class_", function->closure_type->name);
        fprintf(ctx->output, "    %s *%s = (%s *)vo_weak_target(vo_closure_arg);\n"
                        "    if (!%s) abort();\n",
                type, environment, type, environment);
        for (Binding *capture = function->captures; capture; capture = capture->next) {
            const char *slot = emit_c_name("vo_v_", capture->name);
            const char *source = emit_c_format("%s->%s", environment,
                                        emit_c_name("vo_field_", capture->name));
            bind(capture->name, capture->type);
            locals->class_type = capture->class_type;
            locals->list_type = capture->list_type;
            locals->exception_value = capture->exception_value;
            if (capture->type == WEAK) {
                fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot, source);
                emit_c_lowering_track_weak(ctx, slot);
            } else {
                Value copy = emit_c_lowering_read_storage(ctx, capture->type, source);
                fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(capture->type), slot,
                        emit_c_lowering_storage_code(copy, capture->type, 1));
                emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, capture->type);
            }
        }
    }
    if (current_struct && !function->static_method)
        bind("this", current_struct->type);
    if (function->owner && !constructing && !function->static_method) {
        const char *slot = emit_c_name("vo_v_", "this");
        bind("this", WEAK);
        locals->class_type = function->owner;
        fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(vo_this_arg);\n", slot);
        emit_c_lowering_track_weak(ctx, slot);
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        bind(parameter->name, parameter->type);
        locals->class_type = parameter->class_type;
        locals->list_type = parameter->list_type;
        if (parameter->type == WEAK) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot,
                    emit_c_name("vo_arg_", parameter->name));
            emit_c_lowering_track_weak(ctx, slot);
        } else if (emit_c_managed_struct(parameter->type)) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            fprintf(ctx->output, "    %s %s = %s(%s);\n", emit_c_type(parameter->type), slot,
                    emit_c_struct_helper(parameter->type, "vo_struct_copy_"), emit_c_parameter_name(parameter));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, parameter->type);
        } else if (base_value_type(parameter->type) == TEXT) {
            const char *slot = emit_c_name("vo_v_", parameter->name);
            const char *payload = emit_c_text_slot(slot, parameter->type);
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(parameter->type), slot,
                    emit_c_parameter_name(parameter));
            fprintf(ctx->output, "    %s = vo_string_copy(%s);\n", payload, payload);
            emit_c_track_text(ctx->output, &ctx->temporary_id, payload);
        }
    }
    if (constructing) {
        Class *base = function->owner->base;
        const char *slot = emit_c_name("vo_v_", "this");
        if (base) {
            Expression *arguments = NULL;
            if (body && body->kind == SUPER) {
                locate(body->token);
                arguments = body->value->arguments;
                body = body->next;
            } else if (base->constructor && base->constructor->parameters) {
                fail("derived constructor must call super(...) with arguments");
            }
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *values = emit_c_lowering_constructor_arguments(ctx, base, 0, arguments);
            if (base->constructor)
                emit_c_lowering_call_constructor(ctx, base, "&vo_this_arg->base", values);
            emit_c_lowering_cleanup_to(ctx, boundary);
        }
        bind("this", OBJECT);
        locals->class_type = function->owner;
        fprintf(ctx->output, "    %s *%s = vo_this_arg;\n",
                emit_c_symbol("vo_class_", function->owner->name), slot);
    }
    returned = emit_c_lower_statements(ctx, function, body);
    if (!returned && function->type != VOID)
        fail("function '%s' must return %s", function->name.text, type_name(function->type));
    if (!returned) {
        emit_c_lowering_cleanup_to(ctx, "vo_function_scope");
        fputs("    vo_exception_frame_pop(&vo_function_exception);\n", ctx->output);
    }
    if (!returned && emit_c_is_entry(function))
        fputs(emit_c_entry_return(), ctx->output);
    fputs("}\n\n", ctx->output);
}

void emit_c_lower_program_functions(EmitCContext *ctx) {
    StructType **next_struct = &struct_layouts;
    Class **next_class = &classes;
    Function **next_function = &functions;
    /* Inference can append declarations while lowering any function body. */
    for (;;) {
        if (!*next_struct && !*next_class && !*next_function) {
            if (!emit_c_prepare_generic_interface_dispatches(&ctx->interface_implementations))
                break;
            continue;
        }
        if (*next_struct) {
            StructType *structure = *next_struct;
            if (structure->constructor) {
                locate(structure->constructor->name);
                lower_function(ctx, structure->constructor);
            }
            for (Function *method = structure->methods; method; method = method->next) {
                if (method->generic_template)
                    continue;
                locate(method->name);
                lower_function(ctx, method);
            }
            next_struct = &structure->layout_next;
            continue;
        }
        if (!*next_class) {
            Function *function = *next_function;
            locate(function->name);
            if (!function->external && !function->builtin_file && !function->builtin_console && !function->builtin_process &&
                !function->abstract_method)
                lower_function(ctx, function);
            next_function = &function->next;
            continue;
        }
        Class *class_type = *next_class;
        current_class = class_type;
        current_struct = NULL;
        ctx->current_function = NULL;
        reset_bindings();
        for (Binding *field = class_type->fields; field; field = field->next) {
            if (!field->native_resource_contract.text)
                continue;
            Function *release = emit_c_resource_contract(ctx, field->native_resource_contract);
            field->native_resource_release = release;
            field->native_resource_pointee = release->parameters->type;
            field->native_resource_const = release->parameters->native_pointer == 1;
        }
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            locate(field->class_name.text ? field->class_name : class_type->name);
            emit_c_static_initializer(ctx, field);
        }
        if (class_type->constructor) {
            locate(class_type->constructor->name);
            lower_function(ctx, class_type->constructor);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            locate(method->name);
            lower_function(ctx, method);
        }
        next_class = &class_type->next;
    }
    current_class = NULL;
    current_struct = NULL;
    ctx->current_function = NULL;
}

