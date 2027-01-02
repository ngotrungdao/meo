#include "../codegen/c/emit_c_runtime.h"
#include "../codegen/c/emit_c_functions.h"
#include "../codegen/c/emit_c_literals.h"
#include <string.h>
#include "../codegen/c/emit_c_dispatch.h"
#include "../codegen/c/emit_c_debug.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_statements.h"
#include "../codegen/c/emit_c_statics.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

static int exception_frame_value_type(Type type) {
    if (type == WEAK || type == OBJECT || type == EMBEDDED || type == TEXT ||
        type == NULL_TEXT || emit_c_managed_value(type))
        return 0;
    StructType *structure = struct_for_type(base_value_type(type));
    return !structure || (!structure->exception_type && !structure->native_opaque);
}

static int exception_frame_try_in(Statement *statements) {
    for (Statement *statement = statements; statement; statement = statement->next) {
        if (statement->kind == TRY)
            return 1;
        if (exception_frame_try_in(statement->body) ||
            exception_frame_try_in(statement->alternative) ||
            exception_frame_try_in(statement->finally_body))
            return 1;
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            if (exception_frame_try_in(clause->body))
                return 1;
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            if (exception_frame_try_in(arm->body))
                return 1;
    }
    return 0;
}

static int exception_frame_name_count(Statement *statements, const char *name) {
    int count = 0;
    for (Statement *statement = statements; statement; statement = statement->next) {
        if (statement->kind == DECLARE && exception_frame_value_type(statement->type) &&
            equal(statement->token.text, name))
            ++count;
        count += exception_frame_name_count(statement->body, name);
        count += exception_frame_name_count(statement->alternative, name);
        count += exception_frame_name_count(statement->finally_body, name);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            count += exception_frame_name_count(clause->body, name);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            count += exception_frame_name_count(arm->body, name);
    }
    return count;
}

static void exception_frame_mark_statements(Statement *statements, Statement *root) {
    for (Statement *statement = statements; statement; statement = statement->next) {
        statement->exception_frame_storage =
            statement->kind == DECLARE && exception_frame_value_type(statement->type) &&
            exception_frame_name_count(root, statement->token.text) == 1;
        exception_frame_mark_statements(statement->body, root);
        exception_frame_mark_statements(statement->alternative, root);
        exception_frame_mark_statements(statement->finally_body, root);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            exception_frame_mark_statements(clause->body, root);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            exception_frame_mark_statements(arm->body, root);
    }
}

static int exception_frame_has_storage(Statement *statements) {
    for (Statement *statement = statements; statement; statement = statement->next) {
        if (statement->exception_frame_storage)
            return 1;
        if (exception_frame_has_storage(statement->body) ||
            exception_frame_has_storage(statement->alternative) ||
            exception_frame_has_storage(statement->finally_body))
            return 1;
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            if (exception_frame_has_storage(clause->body))
                return 1;
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            if (exception_frame_has_storage(arm->body))
                return 1;
    }
    return 0;
}

static int mark_exception_frame_storage(Function *function) {
    if (!exception_frame_try_in(function->body))
        return 0;
    exception_frame_mark_statements(function->body, function->body);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        parameter->exception_frame_storage =
            parameter->library_struct_pointer != 2 &&
            exception_frame_value_type(parameter->type) &&
            exception_frame_name_count(function->body, parameter->name) == 0;
    if (exception_frame_has_storage(function->body))
        return 1;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->exception_frame_storage)
            return 1;
    return 0;
}

static void exception_frame_fields(FILE *output, Statement *statements) {
    for (Statement *statement = statements; statement; statement = statement->next) {
        if (statement->exception_frame_storage)
            fprintf(output, "        %s %s;\n", emit_c_type(statement->type),
                    emit_c_name("meo_frame_", statement->token.text));
        exception_frame_fields(output, statement->body);
        exception_frame_fields(output, statement->alternative);
        exception_frame_fields(output, statement->finally_body);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            exception_frame_fields(output, clause->body);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            exception_frame_fields(output, arm->body);
    }
}

static void exception_frame_definitions_in(FILE *output, Statement *statements,
                                          int definitions) {
    for (Statement *statement = statements; statement; statement = statement->next) {
        if (statement->exception_frame_storage) {
            const char *name = emit_c_name("meo_v_", statement->token.text);
            if (definitions)
                fprintf(output, "#define %s (meo_exception_state->%s)\n", name,
                        emit_c_name("meo_frame_", statement->token.text));
            else
                fprintf(output, "#undef %s\n", name);
        }
        exception_frame_definitions_in(output, statement->body, definitions);
        exception_frame_definitions_in(output, statement->alternative, definitions);
        exception_frame_definitions_in(output, statement->finally_body, definitions);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            exception_frame_definitions_in(output, clause->body, definitions);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            exception_frame_definitions_in(output, arm->body, definitions);
    }
}

static void exception_frame_definitions(FILE *output, Function *function,
                                        int definitions) {
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->exception_frame_storage) {
            const char *name = emit_c_parameter_name(parameter);
            if (definitions)
                fprintf(output, "    meo_exception_state->%s = %s;\n#define %s (meo_exception_state->%s)\n",
                        emit_c_name("meo_frame_", parameter->name), name, name,
                        emit_c_name("meo_frame_", parameter->name));
            else
                fprintf(output, "#undef %s\n", name);
        }
    for (Statement *statement = function->body; statement; statement = statement->next)
        exception_frame_definitions_in(output, statement, definitions);
}

static void emit_exception_frame_type(FILE *output, Function *function,
                                      const char *state_type) {
    fprintf(output, "    typedef struct %s { MeoOwner cleanup_owner;\n", state_type);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->exception_frame_storage)
            fprintf(output, "        %s %s;\n", emit_c_type(parameter->type),
                    emit_c_name("meo_frame_", parameter->name));
    exception_frame_fields(output, function->body);
    fprintf(output, "    } %s;\n", state_type);
}

/* A single string argument can stay borrowed through a scalar adapter
   when every statement is a local initializer, guard or return. Exclude
   stores, captures, control transfers and calls with unproved effects. */
static int scalar_adapter_expression(Expression *expr, const char *parameter) {
    for (; expr; expr = expr->next) {
        if (expr->kind == VARIABLE && equal(expr->token.text, parameter)) return 0;
        if (expr->kind == LITERAL && expr->token.kind == TEMPLATE) return 0;
        if (expr->kind == CALL && find_struct(expr->token)) {
            if (!scalar_adapter_expression(expr->arguments, parameter)) return 0;
            continue;
        }
        if (expr->kind != VARIABLE && expr->kind != LITERAL &&
            expr->kind != BINARY && expr->kind != METHOD) return 0;
        if (!scalar_adapter_expression(expr->left, parameter) ||
            !scalar_adapter_expression(expr->right, parameter) ||
            !scalar_adapter_expression(expr->arguments, parameter)) return 0;
    }
    return 1;
}

static int scalar_adapter(Function *fn) {
    Binding *p = fn->parameters;
    if (!p || p->next || p->type != TEXT || fn->owner || fn->struct_owner ||
        fn->closure_invoke || fn->task_body || !fn->body) return 0;
    Statement *first = fn->body;
    if (emit_c_has_call_site(fn)) {
        Expression *call = first->value->left, *error = first->value->right;
        if (!error || error->kind != CALL || error->arguments || !call ||
            call->kind != CALL || !call->arguments || call->arguments->next ||
            call->arguments->kind != VARIABLE || !equal(call->arguments->token.text, p->name))
            return 0;
        Function *target = find_function(call->token);
        return target && has_nullable_storage(target->type) && target->body &&
            target->body->kind == DECLARE && scalar_adapter(target);
    }
    if (first->kind != DECLARE || first->type != TYPE_UINT8 || !first->value ||
        first->value->kind != LITERAL || first->value->token.kind == TEMPLATE) return 0;
    /* Both adapter forms consume the string in the first native call.
       A result record may stage the scalar outside the unsafe block. */
    Statement *block = first->next;
    int staged = block && block->kind == DECLARE && !block->value;
    if (staged) block = block->next;
    if (!block || block->kind != BLOCK || !block->unsafe_block) return 0;
    Statement *value = block->body;
    if (!value || !value->value || value->value->kind != CALL) return 0;
    if (staged) {
        if (value->kind != ASSIGN || value->next || value->assign_if_absent ||
            !value->destination || value->destination->kind != VARIABLE ||
            !equal(value->destination->token.text, first->next->token.text) ||
            equal(value->destination->token.text, p->name)) return 0;
    } else if (value->kind != DECLARE || block->next) return 0;
    Function *native = find_function(value->value->token);
    Expression *arg = value->value->arguments;
    if (!native || !native->external || !native->atomic_safe || !native->parameters ||
        native->parameters->type != TEXT || !arg || arg->kind != VARIABLE ||
        !equal(arg->token.text, p->name) || !arg->next || arg->next->next ||
        arg->next->kind != VARIABLE || !equal(arg->next->token.text, first->token.text))
        return 0;
    Statement *guard = staged ? block->next : value->next;
    if (staged) {
        if (guard && guard->kind == DECLARE) {
            if (!scalar_adapter_expression(guard->value, p->name)) return 0;
            guard = guard->next;
        }
        if (guard && guard->kind == IF) {
            Statement *write = guard->body;
            if (guard->alternative || !write || write->next || write->kind != ASSIGN ||
                !write->destination || write->destination->kind != VARIABLE ||
                !equal(write->destination->token.text, first->token.text) ||
                !scalar_adapter_expression(guard->value, p->name) ||
                !scalar_adapter_expression(write->value, p->name)) return 0;
            guard = guard->next;
        }
        return guard && guard->kind == RETURN && !guard->next &&
               scalar_adapter_expression(guard->value, p->name);
    }
    return guard && guard->kind == IF && !guard->alternative && guard->body &&
        !guard->body->next && (guard->body->kind == RETURN || guard->body->kind == THROW) && guard->next &&
        guard->next->kind == RETURN && !guard->next->next &&
        scalar_adapter_expression(guard->value, p->name) &&
        scalar_adapter_expression(guard->body->value, p->name) &&
        scalar_adapter_expression(guard->next->value, p->name);
}

/* A single synchronous forwarder cannot assign, retain or release its
   parameters. The caller owns every string until the native call returns. */
int emit_c_forwards_string_views(Function *function) {
    if (scalar_adapter(function)) return 1;
    Statement *block = function->body;
    if (!block || block->next || block->kind != BLOCK || !block->unsafe_block ||
        function->owner || function->struct_owner || function->task_body ||
        function->closure_invoke || !function->parameters) return 0;
    Statement *ret = block->body;
    if (!ret || ret->next || ret->kind != RETURN || !ret->value ||
        ret->value->kind != CALL || ret->value->type_arguments) return 0;
    Function *target = find_function(ret->value->token);
    if (!target || !target->external || !target->atomic_safe) return 0;
    Expression *arg = ret->value->arguments;
    Binding *native = target->parameters;
    if (function->parameters->type != TEXT) return 0;
    for (Binding *p = function->parameters; p; p = p->next) {
        if ((p->type != TEXT && p->type != INTEGER) || !native ||
            native->type != p->type || native->native_pointer || native->native_erased_pointer || !arg ||
            arg->kind != VARIABLE || arg->argument_label ||
            !equal(p->name, arg->token.text)) return 0;
        arg = arg->next;
        native = native->next;
    }
    return !arg && !native;
}

static void lower_body(EmitCContext *ctx, Function *function) {
    int returned;
    int exception_frame = mark_exception_frame_storage(function);
    int constructing = class_initializer(function);
    Statement *body = function->body;
    int borrow_views = emit_c_forwards_string_views(function);
    const char *exception_state_type = exception_frame ?
        emit_c_format("MeoExceptionState_%s", emit_c_function_name(function)) : NULL;
    if (function->native_result_release.text && !function_resource_eligible(function))
        fail("NativeResource returns require an internal top-level function or concrete class method");
    reset_bindings();
    ctx->active_exception_context = NULL;
    ctx->catch_depth = 0;
    ctx->finally_depth = 0;
    ctx->atomic_depth = 0;
    meo_context->current_class = function->owner;
    meo_context->current_struct = function->struct_owner;
    ctx->current_function = function;
    meo_context->current_this_live = function->owner && !constructing && !function->static_method;
    int trace_only = borrow_views && body->kind == BLOCK && (is_integer_type(function->type) || function->type == BOOL);
    if (trace_only)
        fputs("#if defined(__OPTIMIZE__) && (defined(__clang__) || defined(__GNUC__))\n"
              "__attribute__((always_inline))\n#endif\n", ctx->output);
    if (emit_c_has_library_inout(function))
        emit_c_inout_signature(ctx->output, function);
    else if (emit_c_has_call_site(function)) {
        emit_c_signature(ctx->output, function);
        fprintf(ctx->output, " { return %s_at(%s, NULL, 0); }\n",
                emit_c_function_name(function), emit_c_parameter_name(function->parameters));
        emit_c_site_signature(ctx->output, function);
    } else
        emit_c_signature(ctx->output, function);
    fputs(" {\n", ctx->output);
    emit_c_debug_function_begin(ctx, function);
    fputs("#ifdef MEO_TASKS\n    if (MEO_TASK_FRAME) meo_task_check_stack();\n#endif\n", ctx->output);
    /* The mutable value must live in the caller, not in an automatic object
       of the function containing the try/setjmp.  Even nested catches may
       observe writes made before longjmp.  Parameters cannot be shadowed by
       locals, so a body-local macro gives all existing place lowering paths
       the same addressable caller-owned storage. */
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->library_struct_pointer == 2) {
            fprintf(ctx->output, "    *%s = %s;\n#define %s (*%s)\n",
                    emit_c_name("meo_inout_", parameter->name), emit_c_parameter_name(parameter),
                    emit_c_parameter_name(parameter), emit_c_name("meo_inout_", parameter->name));
        }
    if (emit_c_is_entry(function)) {
        fputs("#ifndef MEO_TASKS\n    if (!meo_configure_traces(meo_active_runtime)) return EXIT_FAILURE;\n#endif\n",
              ctx->output);
        fputs("#if defined(MEO_PROCESS_ARGV) && !defined(MEO_TASKS)\n    meo_process_init(meo_argc, meo_argv);\n#endif\n", ctx->output);
        fputs("    if (atexit(meo_cleanup_statics) != 0) {\n"
              "        fputs(\"MEO could not register static cleanup\\n\", stderr);\n"
              "        meo_cleanup_and_exit();\n"
              "    }\n", ctx->output);
    }
    if (exception_frame) {
        emit_exception_frame_type(ctx->output, function, exception_state_type);
        fprintf(ctx->output, "    %s *meo_exception_state = calloc(1, sizeof(*meo_exception_state));\n"
                             "    if (!meo_exception_state) {\n"
                             "        meo_out_of_memory(\"MEO exception storage failed\\n\");\n"
                             "    }\n", exception_state_type);
        fputs("    MeoOwner *meo_function_scope = meo_owners;\n"
              "    meo_exception_state->cleanup_owner = (MeoOwner){.previous = meo_owners,\n"
              "        .value_slot = &meo_exception_state, .drop_value = meo_heap_frame_drop};\n"
              "    meo_owners = &meo_exception_state->cleanup_owner;\n",
              ctx->output);
        exception_frame_definitions(ctx->output, function, 1);
    } else {
        fputs("    MeoOwner *meo_function_scope = meo_owners;\n", ctx->output);
    }
    const char *label = function->name.text;
    if (function->task_body) label = function->isolate_body ? "<isolate>" : "<async>";
    else if (function->closure_invoke) label = "<lambda>";
    else if (function->owner || function->struct_owner)
        label = emit_c_format("%s.%s", function->owner ? function->owner->name.text :
                              function->struct_owner->name.text, label);
    fprintf(ctx->output, "    static const MeoTraceFunction meo_function_info = {%s, %s};\n"
                         "    volatile int meo_source_line = %d;\n",
            emit_c_quoted_text(label, label + strlen(label)),
            emit_c_quoted_source_path(function->name.path ? function->name.path : "<generated>"),
            function->name.line);
    fputs("    MeoExceptionFrame meo_function_exception;\n"
          "    meo_exception_frame_push(&meo_function_exception, meo_function_scope);\n"
          "    meo_function_exception.function = &meo_function_info;\n"
          "    meo_function_exception.line = &meo_source_line;\n", ctx->output);
    /* Keep the trace and task checkpoints. These scalar forwarders have
       no local catch or finally, so unwind can forward directly. */
    if (trace_only)
        fputs("    meo_function_exception.trace_only = 1;\n", ctx->output);
    else
        fputs("    if (setjmp(meo_function_exception.target) != 0) {\n"
          "        meo_exception_frame_pop(&meo_function_exception);\n"
          "        meo_exception_forward();\n"
          "        abort();\n"
          "    }\n", ctx->output);
    if (function->type == WEAK) {
        /* A finally exception can longjmp to a catch in this same function. */
        fputs("    MeoWeakControl *volatile meo_return_weak = NULL;\n", ctx->output);
        emit_c_lowering_track_weak(ctx, "meo_return_weak");
    }
    if (function->native_result_release.text) {
        Function *release = emit_c_resource_contract(ctx, function->result_release);
        emit_c_resource_owner(ctx, release, "meo_pending_resource_owner", NULL);
    }
    if (function->closure_invoke) {
        const char *environment = "meo_closure_environment";
        const char *type = emit_c_symbol("meo_class_", function->closure_type->name);
        fprintf(ctx->output, "    %s *%s = (%s *)%s;\n"
                        "    if (!%s) abort();\n",
                type, environment, type, function->task_body ? "meo_closure_arg" :
                "meo_weak_target(meo_closure_arg)", environment);
        for (Binding *capture = function->captures; capture; capture = capture->next) {
            const char *slot = emit_c_name("meo_v_", capture->name);
            const char *source = emit_c_format("%s->%s", environment,
                                        emit_c_name("meo_field_", capture->name));
            bind_parameter(capture);
            if (function->task_body) {
                /* A task owns its single-use environment across setjmp/longjmp. */
                fprintf(ctx->output, "#define %s (%s)\n", slot, source);
                continue;
            }
            if (capture->type == WEAK) {
                fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n", slot, source);
                emit_c_lowering_track_weak(ctx, slot);
            } else {
                Value copy = emit_c_lowering_read_storage(ctx, capture->type, source);
                fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(capture->type), slot,
                        emit_c_lowering_storage_code(copy, capture->type, 1));
                emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, capture->type);
            }
        }
    }
    if (meo_context->current_struct && !function->static_method)
        bind_receiver(function, meo_context->current_struct->type);
    if (function->owner && !constructing && !function->static_method) {
        const char *slot = emit_c_name("meo_v_", "this");
        bind_receiver(function, WEAK);
        fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(meo_this_arg);\n", slot);
        emit_c_lowering_track_weak(ctx, slot);
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        bind_parameter(parameter);
        if (parameter->resource_mode) {
            const char *slot = emit_c_name("meo_v_", parameter->name);
            const char *arg = emit_c_name("meo_arg_", parameter->name);
            const char *epoch = emit_c_name("meo_epoch_", parameter->name);
            fprintf(ctx->output, "    MeoWeakControl *volatile %s = meo_weak_from_owner((MeoObject *)%s);\n"
                    "    const uint64_t %s = %s ? %s->view_epoch : UINT64_MAX;\n",
                    slot, arg, epoch, arg, arg);
            emit_c_lowering_track_weak(ctx, slot);
            meo_context->locals->native_resource_code = emit_c_format("meo_resource_target(%s, %s)", slot, epoch);
        } else if (parameter->type == WEAK) {
            const char *slot = emit_c_name("meo_v_", parameter->name);
            fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n", slot,
                    emit_c_name("meo_arg_", parameter->name));
            emit_c_lowering_track_weak(ctx, slot);
        } else if (emit_c_managed_struct(parameter->type)) {
            const char *slot = emit_c_name("meo_v_", parameter->name);
            fprintf(ctx->output, "    %s %s = %s(%s);\n", emit_c_type(parameter->type), slot,
                    emit_c_struct_helper(parameter->type, "meo_struct_copy_"), emit_c_parameter_name(parameter));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, parameter->type);
        } else if (base_value_type(parameter->type) == TEXT) {
            const char *slot = emit_c_name("meo_v_", parameter->name);
            const char *payload = emit_c_text_slot(slot, parameter->type);
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(parameter->type), slot,
                    emit_c_parameter_name(parameter));
            if (borrow_views) continue;
            fprintf(ctx->output, "    %s = meo_string_copy(%s);\n", payload, payload);
            emit_c_track_text(ctx->output, &ctx->temporary_id, payload);
        }
    }
    if (constructing) {
        Class *base = function->owner->base;
        const char *slot = emit_c_name("meo_v_", "this");
        /* Suppress implicit scheduling through base and field initialization
           and their helpers. Normal owner unwinding also covers failed entry. */
        fputs("#ifdef MEO_TASKS\n    MeoOwner meo_construction_guard;\n"
              "    meo_atomic_enter(&meo_construction_guard);\n#endif\n", ctx->output);
        if (base) {
            Expression *arguments = NULL;
            if (body && body->kind == SUPER) {
                locate(body->token);
                arguments = body->value->arguments;
                body = body->next;
            } else require_implicit_super(function);
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            const char *values = emit_c_lowering_constructor_arguments(ctx, base, 0, arguments);
            if (base->constructor)
                emit_c_lowering_call_constructor(ctx, class_constructor(base, arguments), "&meo_this_arg->base", values);
            emit_c_lowering_cleanup_to(ctx, boundary);
        }
        bind_receiver(function, OBJECT);
        fprintf(ctx->output, "    %s *%s = meo_this_arg;\n",
                emit_c_symbol("meo_class_", function->owner->name), slot);
    }
    if (ctx->debug)
        fputs("#ifdef MEO_RUNTIME_VALIDATE\n"
              "    const uint64_t *volatile meo_debug_snapshot = meo_debug_inspect();\n"
              "#endif\n", ctx->output);
    if (ctx->debug_tasks)
        fputs("#ifdef MEO_DEBUG_TASKS\n"
              "    const uint64_t *volatile meo_debug_tasks = meo_active_runtime->debug_tasks;\n"
              "#endif\n", ctx->output);
    emit_c_debug_locals_sync(ctx, NULL, NULL, 1);
    returned = emit_c_lower_statements(ctx, function, body);
    require_function_exit(function, !returned);
    if (!returned) {
        emit_c_lowering_cleanup_to(ctx, "meo_function_scope");
        fputs("    meo_exception_frame_pop(&meo_function_exception);\n", ctx->output);
        emit_c_inout_copyback(ctx->output, function);
    }
    if (!returned && emit_c_is_entry(function))
        fputs(emit_c_entry_return(), ctx->output);
    /* The C compiler cannot see all proven exits (notably longjmp
       from an exception and tests proved by an enclosing guard). */
    if (returned && function->type != VOID)
        fputs("    abort();\n", ctx->output);
    fputs("}\n\n", ctx->output);
    if (function->task_body)
        for (Binding *capture = function->captures; capture; capture = capture->next)
            fprintf(ctx->output, "#undef %s\n", emit_c_name("meo_v_", capture->name));
    if (exception_frame)
        exception_frame_definitions(ctx->output, function, 0);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->library_struct_pointer == 2)
            fprintf(ctx->output, "#undef %s\n", emit_c_parameter_name(parameter));
    if (emit_c_has_library_inout(function)) {
        emit_c_signature(ctx->output, function);
        fputs(" {\n    ", ctx->output);
        if (function->type != VOID)
            fputs("return ", ctx->output);
        fprintf(ctx->output, "%s(", emit_c_inout_name(function));
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            fprintf(ctx->output, "%s%s", parameter == function->parameters ? "" : ", ",
                    emit_c_parameter_name(parameter));
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            if (parameter->library_struct_pointer == 2)
                fprintf(ctx->output, ", &%s", emit_c_parameter_name(parameter));
        fputs(");\n}\n\n", ctx->output);
    }
}

/* Lower even dead bodies for diagnostics. Keep ranges in emission order so
   static initializers between them survive without parsing generated C. */
static void lower_function(EmitCContext *ctx, Function *function) {
    EmitBody *body = allocate(sizeof(*body));
    *body = (EmitBody){.function = function, .begin = ftell(ctx->output)};
    if (ctx->last_body) ctx->last_body->next = body;
    else ctx->bodies = body;
    ctx->last_body = body;
    unsigned saved = ctx->features;
    ctx->features = 0;
    lower_body(ctx, function);
    emit_c_debug_function_end(ctx);
    body->features = ctx->features;
    ctx->features = saved;
    body->end = ftell(ctx->output);
    if (body->begin < 0 || body->end < body->begin)
        fail("cannot measure temporary C output");
    ctx->current_function = NULL;
}

void emit_c_lower_program_functions(EmitCContext *ctx) {
    StructType **next_struct = &meo_context->struct_layouts;
    Class **next_class = &meo_context->classes;
    Function **next_function = &meo_context->functions;
    /* Closure lowering can still append synthetic classes and task bodies. */
    while (*next_struct || *next_class || *next_function) {
        if (*next_struct) {
            StructType *structure = *next_struct;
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
            if (!function->external &&
                !function->abstract_method)
                lower_function(ctx, function);
            next_function = &function->next;
            continue;
        }
        Class *class_type = *next_class;
        meo_context->current_class = class_type;
        meo_context->current_struct = NULL;
        ctx->current_function = NULL;
        reset_bindings();
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            locate(field->class_name.text ? field->class_name : class_type->name);
            emit_c_static_initializer(ctx, field);
        }
        for (Function *ctor = class_type->constructor; ctor; ctor = ctor->next_constructor) {
            locate(ctor->name);
            lower_function(ctx, ctor);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            locate(method->name);
            lower_function(ctx, method);
        }
        next_class = &class_type->next;
    }
    meo_context->current_class = NULL;
    meo_context->current_struct = NULL;
    ctx->current_function = NULL;
}
