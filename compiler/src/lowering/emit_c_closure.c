#include "../codegen/c/emit_c_closure.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
#include "../codegen/c/emit_c_names.h"
#include <string.h>

Class *emit_c_prepare_closure(Expression *expression, StructType *callable) {
    Function *lambda = expression->lambda;
    if (!lambda)
        fail("invalid closure literal");
    if (lambda->closure_type) {
        if (lambda->closure_signature != callable)
            fail("closure literal is used with incompatible callable signatures");
        return lambda->closure_type;
    }
    analyze_closure(lambda, callable);
    lambda->closure_invoke = 1;
    lambda->lexical_class = access_class();
    lambda->lexical_struct = access_struct();
    lambda->static_method = 1;
    lambda->name.text = emit_c_format("%s_invoke", lambda->name.text);

    Class *class_type = allocate(sizeof(*class_type));
    class_type->name = lambda->name;
    class_type->name.text = emit_c_format("<closure:%s>", lambda->name.text);
    class_type->generated_closure = 1;
    class_type->fields = lambda->captures;
    class_type->methods = lambda;
    lambda->owner = class_type;
    lambda->closure_type = class_type;
    Class **tail = &meo_context->classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = class_type;
    return class_type;
}

static const char *lower_environment(EmitCContext *ctx, Expression *expression, StructType *callable,
                                     const char *strong_owner_name, const char **owner_entry_out) {
    Class *class_type = emit_c_prepare_closure(expression, callable);
    const char *owner = strong_owner_name ?
                        emit_c_name("meo_owner_", strong_owner_name) :
                        emit_c_format("meo_lambda_owner_%d", ++ctx->temporary_id);
    const char *environment = strong_owner_name ?
                              emit_c_name("meo_closure_", strong_owner_name) :
                              emit_c_format("meo_lambda_environment_%d", ++ctx->temporary_id);
    const char *environment_type = emit_c_symbol("meo_class_", class_type->name);
    fprintf(ctx->output, "    MeoOwner %s;\n"
                    "    %s *%s = meo_new_owner(&%s, &%s_type);\n",
            owner, environment_type, environment, owner, environment_type);
    if (owner_entry_out)
        *owner_entry_out = owner;
    for (Binding *capture = expression->lambda->captures; capture; capture = capture->next) {
        const char *field = emit_c_format("%s->%s", environment,
                                   emit_c_name("meo_field_", capture->name));
        const char *source = meo_context->current_struct && meo_context->current_struct->enum_type && equal(capture->name, "this") ?
                             emit_c_lowering_struct_this_code(ctx) : emit_c_name("meo_v_", capture->name);
        if (capture->exception_value)
            source = emit_c_format("(*%s)", source);
        if (capture->type == WEAK) {
            fprintf(ctx->output, "    %s = meo_weak_copy(%s);\n", field, source);
        } else {
            Value copy = emit_c_lowering_read_storage(ctx, capture->type, source);
            fprintf(ctx->output, "    %s = %s;\n", field,
                    emit_c_lowering_storage_code(copy, capture->type, 1));
        }
    }
    return environment;
}

const char *emit_c_launch_task(EmitCContext *ctx, Expression *expression, Class *type,
                               const char *slot) {
    if (type && type->isolate && (expression->kind != LAMBDA || !expression->lambda->isolate_body))
        fail("Isolate<T> requires an isolate initializer");
    if (!type || !type->task_result || expression->kind != LAMBDA || !expression->lambda->task_body)
        fail("Task<T> requires an async block and a strong or embedded owner");
    Type result = type->task_result;
    if (type->isolate != expression->lambda->isolate_body)
        fail("isolate and async initializers cannot be interchanged");
    if (type->isolate && !isolate_value(result))
        fail("isolate result must be a plain value or string");
    StructType *structure = struct_for_type(base_value_type(result));
    if (!type->isolate && !task_result_supported(structure, 0))
        fail("task result must be a value without object references");
    Function *body = expression->lambda;
    StructType *signature = analyze_task_closure(body, result);
    const char *owner = emit_c_format("meo_task_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    MeoOwner %s;\n    MeoTaskHandle *%s = meo_new_owner(&%s, &%s_type);\n",
            owner, slot, owner, emit_c_symbol("meo_class_", type->name));
    const char *env_owner;
    lower_environment(ctx, expression, signature, NULL, &env_owner);
    emit_c_note_task(ctx, body);
    fprintf(ctx->output, "    meo_cleanup_to(&%s);\n"
                         "    %s(%s, &%s, %s_task, %s, %s);\n",
            env_owner, type->isolate ? "meo_isolate_launch" : "meo_task_launch",
            slot, env_owner, emit_c_function_name(body),
            result == VOID ? "0" : emit_c_format("sizeof(%s)", emit_c_type(result)),
            result == TEXT ? "meo_list_drop_text" : result == NULL_TEXT ? "meo_list_drop_maybe_text" :
            emit_c_managed_struct(result) ? emit_c_struct_helper(result, "meo_struct_drop_") : "NULL");
    return owner;
}

Value emit_c_lower_lambda(EmitCContext *ctx, Expression *expression, Type expected,
                          const char *strong_owner_name,
                          const char **environment_out,
                          const char **owner_entry_out) {
    StructType *callable = struct_for_type(base_value_type(expected));
    emit_c_reference(ctx, expression->lambda);
    if (expression->lambda->isolate_body)
        fail("isolate requires a strong or embedded Isolate<T> owner");
    if (expression->lambda->task_body)
        fail("async requires a strong or embedded Task<T> owner");
    if (!callable || !callable->callable_type)
        fail("closure literal requires an expected callable type");
    const char *environment = lower_environment(ctx, expression, callable, strong_owner_name, owner_entry_out);
    if (environment_out)
        *environment_out = environment;
    const char *slot = strong_owner_name ? emit_c_name("meo_v_", strong_owner_name) :
                       emit_c_format("meo_lambda_callable_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = (%s){.target = meo_weak_from_owner((MeoObject *)%s), "
                    ".invoke = %s};\n",
            emit_c_type(callable->type), slot, emit_c_type(callable->type), environment,
            emit_c_function_name(expression->lambda));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, callable->type);
    return (Value){slot, callable->type};
}

Value emit_c_lower_embedded_closure_create(EmitCContext *ctx, Expression *method, Binding *field) {
    Expression *closure = method->arguments;
    if (!field->callable_signature || field->type != EMBEDDED)
        fail("create requires an embedded callable field");
    if (!closure || closure->next || closure->kind != LAMBDA ||
        closure->argument_label)
        fail("embedded callable create requires one closure literal");
    Expression *field_expression = method->left;
    Binding *parent = object_binding(field_expression->left);
    if (!parent || !parent->class_type)
        fail("embedded callable requires a managed object parent");

    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    const char *parent_target;
    const char *held = NULL;
    if (parent->type == OBJECT) {
        parent_target = emit_c_format("(MeoObject *)%s", emit_c_name("meo_v_", parent->name));
    } else {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, field_expression->left,
                                              parent->class_type, parent->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        parent_target = emit_c_format("meo_target_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoObject *%s = meo_weak_target(%s);\n", parent_target, held);
        fprintf(ctx->output, "    if (%s) {\n", parent_target);
    }

    const char *environment = NULL, *owner = NULL;
    Value callback = emit_c_lower_lambda(ctx, closure, field->callable_signature->type,
                                  NULL, &environment, &owner);
    const char *callback_slot = callback.code;
    const char *parent_field = emit_c_lowering_field_code(field_expression, parent_target);
    const char *parent_handle = emit_c_lowering_callable_field_code(field_expression, parent_target);
    emit_c_drop_storage(ctx->output, parent_handle, field->callable_signature->type);
    fprintf(ctx->output, "    %s = %s(&%s);\n", parent_handle,
            emit_c_struct_helper(field->callable_signature->type, "meo_struct_take_"),
            callback_slot);
    fprintf(ctx->output, "    meo_cleanup_to(&%s);\n", owner);
    fprintf(ctx->output, "    meo_disarm_owner(&%s);\n", owner);
    fprintf(ctx->output, "    meo_commit_child(%s, &%s, (MeoObject *)%s);\n",
            parent_target, parent_field, environment);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, boundary);
    flow_invalidate_receiver();
    return (Value){"(void)0", VOID};
}

