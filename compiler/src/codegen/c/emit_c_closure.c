#include "emit_c_closure.h"
#include "emit_c_callable.h"
#include "emit_c_lowering.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include "emit_c_names.h"
#include <string.h>

typedef struct ClosureName {
    const char *text;
    struct ClosureName *next;
} ClosureName;

static int closure_name_contains(ClosureName *names, const char *text) {
    for (; names; names = names->next)
        if (equal(names->text, text))
            return 1;
    return 0;
}

static void closure_name_add(ClosureName **names, const char *text) {
    if (closure_name_contains(*names, text))
        return;
    ClosureName *name = allocate(sizeof(*name));
    name->text = text;
    name->next = *names;
    *names = name;
}

static void collect_closure_declarations(Statement *statement, ClosureName **names);
static void collect_closure_pattern_declarations(SwitchPattern *pattern,
                                                 ClosureName **names);
static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names);

static void collect_closure_expression_declarations(Expression *expression,
                                                     ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA) {
        collect_closure_expression_declarations(expression->next, names);
        return;
    }
    collect_closure_expression_declarations(expression->left, names);
    collect_closure_expression_declarations(expression->right, names);
    collect_closure_expression_declarations(expression->arguments, names);
    collect_closure_expression_declarations(expression->named_value, names);
    collect_closure_expression_declarations(expression->next, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        collect_closure_pattern_declarations(arm->pattern, names);
        if (arm->pattern && arm->pattern->constant)
            collect_closure_expression_declarations(arm->pattern->constant, names);
        collect_closure_expression_declarations(arm->result, names);
        collect_closure_declarations(arm->body, names);
    }
}

static void collect_closure_pattern_declarations(SwitchPattern *pattern,
                                                 ClosureName **names) {
    if (!pattern)
        return;
    if (pattern->binding.text && pattern->binding.text[0])
        closure_name_add(names, pattern->binding.text);
    for (SwitchBinding *binding = pattern->bindings; binding; binding = binding->next)
        if (binding->nested)
            collect_closure_pattern_declarations(binding->nested, names);
        else if (strcmp(binding->name.text, "_"))
            closure_name_add(names, binding->name.text);
}

static void collect_closure_declarations(Statement *statement, ClosureName **names) {
    for (; statement; statement = statement->next) {
        if (statement->kind == DECLARE || statement->kind == OWN ||
            statement->kind == OBSERVE)
            closure_name_add(names, statement->token.text);
        if (statement->kind == FOR_IN) {
            closure_name_add(names, statement->token.text);
            if (statement->iteration_value.text)
                closure_name_add(names, statement->iteration_value.text);
        }
        collect_closure_expression_declarations(statement->value, names);
        collect_closure_expression_declarations(statement->destination, names);
        collect_closure_declarations(statement->body, names);
        collect_closure_declarations(statement->alternative, names);
        collect_closure_declarations(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            collect_closure_pattern_declarations(arm->pattern, names);
            collect_closure_expression_declarations(arm->result, names);
            collect_closure_declarations(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
            if (clause->binding.text)
                closure_name_add(names, clause->binding.text);
            collect_closure_declarations(clause->body, names);
        }
    }
}

static void collect_closure_references(Expression *expression, ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA) {
        ClosureName *declared = NULL, *references = NULL;
        Function *lambda = expression->lambda;
        for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
            closure_name_add(&declared, parameter->name);
        collect_closure_declarations(lambda->body, &declared);
        collect_closure_statement_references(lambda->body, &references);
        for (ClosureName *reference = references; reference; reference = reference->next)
            if (!closure_name_contains(declared, reference->text))
                closure_name_add(names, reference->text);
    } else if (expression->kind == VARIABLE) {
        closure_name_add(names, expression->token.text);
    }
    if (expression->kind != LAMBDA) {
        collect_closure_references(expression->left, names);
        collect_closure_references(expression->right, names);
        collect_closure_references(expression->arguments, names);
        collect_closure_references(expression->named_value, names);
    }
    collect_closure_references(expression->next, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        if (arm->pattern)
            collect_closure_references(arm->pattern->constant, names);
        collect_closure_references(arm->result, names);
        collect_closure_statement_references(arm->body, names);
    }
}

static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names) {
    for (; statement; statement = statement->next) {
        collect_closure_references(statement->value, names);
        collect_closure_references(statement->destination, names);
        collect_closure_statement_references(statement->body, names);
        collect_closure_statement_references(statement->alternative, names);
        collect_closure_statement_references(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            if (arm->pattern)
                collect_closure_references(arm->pattern->constant, names);
            collect_closure_references(arm->result, names);
            collect_closure_statement_references(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            collect_closure_statement_references(clause->body, names);
    }
}

static int task_result_supported(StructType *structure);

static int isolate_value(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return type != WEAK && type != OBJECT && type != EMBEDDED && !is_native_pointer(type) &&
           (!structure || (!structure->managed && task_result_supported(structure)));
}

static Binding *closure_captures(Function *lambda) {
    ClosureName *declared = NULL, *references = NULL;
    for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
        closure_name_add(&declared, parameter->name);
    collect_closure_declarations(lambda->body, &declared);
    collect_closure_statement_references(lambda->body, &references);
    Binding *captures = NULL;
    Binding **tail = &captures;
    for (Binding *local = locals; local; local = local->next) {
        if (!closure_name_contains(references, local->name) ||
            closure_name_contains(declared, local->name))
            continue;
        StructType *captured = struct_for_type(local->type);
        if (lambda->isolate_body && !(captured && captured->endpoint_message) &&
            (!isolate_value(local->type) || local->exception_value))
            fail("isolate capture '%s' must be a plain value or string", local->name);
        if (resource_borrowed(local)) fail("cannot capture a weak resource parameter");
        if (local->type == OBJECT)
            fail("closure cannot capture strong owner '%s'; capture a weak reference",
                 local->name);
        if (local->type == EMBEDDED)
            fail("closure cannot capture embedded object '%s'; capture a weak reference",
                 local->name);
        if (is_native_pointer(local->type))
            fail("closure cannot capture native pointer '%s'", local->name);
        if (lambda->task_body && local->exception_value)
            fail("async cannot capture an exception; copy its fields first");
        Binding *capture = allocate(sizeof(*capture));
        *capture = *local;
        capture->next = NULL;
        capture->next_declared = NULL;
        capture->smart_class = NULL;
        capture->declaring_class = NULL;
        capture->static_member = 0;
        *tail = capture;
        tail = &capture->next;
    }
    return captures;
}

Class *emit_c_prepare_closure(Expression *expression, StructType *callable) {
    Function *lambda = expression->lambda;
    if (!lambda)
        fail("invalid closure literal");
    if (lambda->closure_type) {
        if (lambda->closure_signature != callable)
            fail("closure literal is used with incompatible callable signatures");
        return lambda->closure_type;
    }
    CallableParameter *expected = callable->callable_parameters;
    Binding *parameter = lambda->parameters;
    for (; expected && parameter; expected = expected->next, parameter = parameter->next) {
        if (parameter->named_parameter)
            fail("closure parameters cannot be named");
        if (parameter->type == WEAK) {
            parameter->class_type = reference_class(parameter->class_name, LIST_NONE);
            require_visible(parameter->class_name, parameter->class_type->exported);
        }
        if (parameter->type != expected->type ||
            (parameter->type == WEAK && parameter->class_type != expected->class_type))
            fail("closure parameter does not match callable '%s'", callable->name.text);
    }
    if (expected || parameter)
        fail("closure parameter count does not match callable '%s'", callable->name.text);
    lambda->type = callable->callable_result;
    lambda->result_class = callable->callable_result_class;
    lambda->closure_signature = callable;
    lambda->captures = closure_captures(lambda);
    lambda->closure_invoke = 1;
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
    Class **tail = &classes;
    while (*tail)
        tail = &(*tail)->next;
    *tail = class_type;
    return class_type;
}

static const char *lower_environment(EmitCContext *ctx, Expression *expression, StructType *callable,
                                     const char *strong_owner_name, const char **owner_entry_out) {
    Class *class_type = emit_c_prepare_closure(expression, callable);
    const char *owner = strong_owner_name ?
                        emit_c_name("vo_owner_", strong_owner_name) :
                        emit_c_format("vo_lambda_owner_%d", ++ctx->temporary_id);
    const char *environment = strong_owner_name ?
                              emit_c_name("vo_closure_", strong_owner_name) :
                              emit_c_format("vo_lambda_environment_%d", ++ctx->temporary_id);
    const char *environment_type = emit_c_symbol("vo_class_", class_type->name);
    fprintf(ctx->output, "    VoOwner %s;\n"
                    "    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            owner, environment_type, environment, owner, environment_type);
    if (owner_entry_out)
        *owner_entry_out = owner;
    for (Binding *capture = expression->lambda->captures; capture; capture = capture->next) {
        const char *field = emit_c_format("%s->%s", environment,
                                   emit_c_name("vo_field_", capture->name));
        const char *source = capture->exception_value ?
                             emit_c_format("(*%s)", emit_c_name("vo_v_", capture->name)) :
                             emit_c_name("vo_v_", capture->name);
        if (capture->type == WEAK) {
            fprintf(ctx->output, "    %s = vo_weak_copy(%s);\n", field, source);
        } else {
            Value copy = emit_c_lowering_read_storage(ctx, capture->type, source);
            fprintf(ctx->output, "    %s = %s;\n", field,
                    emit_c_lowering_storage_code(copy, capture->type, 1));
        }
    }
    return environment;
}

static int task_result_supported(StructType *structure) {
    if (!structure)
        return 1;
    if (structure->exception_type || structure->native_opaque || structure->callable_type ||
        structure->endpoint_message)
        return 0;
    for (Binding *field = structure->fields; field; field = field->next)
        if (field->type == EMBEDDED || field->type == WEAK || is_native_pointer(field->type) ||
            !task_result_supported(struct_for_type(base_value_type(field->type))))
            return 0;
    return 1;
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
    if (!task_result_supported(structure))
        fail("task result must be a value without object references");
    Function *body = expression->lambda;
    StructType *signature = body->closure_signature;
    if (!signature) {
        signature = allocate(sizeof(*signature));
        signature->callable_result = result;
    }
    if (signature->callable_result != result)
        fail("incompatible async result type");
    const char *owner = emit_c_format("vo_task_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoOwner %s;\n    VoTaskHandle *%s = vo_new_owner(&%s, &%s_type);\n",
            owner, slot, owner, emit_c_symbol("vo_class_", type->name));
    const char *env_owner;
    lower_environment(ctx, expression, signature, NULL, &env_owner);
    emit_c_note_task(ctx, body);
    fprintf(ctx->output, "    vo_cleanup_to(&%s);\n"
                         "    %s(%s, &%s, %s_task, %s, %s);\n",
            env_owner, type->isolate ? "vo_isolate_launch" : "vo_task_launch",
            slot, env_owner, emit_c_function_name(body),
            result == VOID ? "0" : emit_c_format("sizeof(%s)", emit_c_type(result)),
            result == TEXT ? "vo_list_drop_text" : result == NULL_TEXT ? "vo_list_drop_maybe_text" :
            emit_c_managed_struct(result) ? emit_c_struct_helper(result, "vo_struct_drop_") : "NULL");
    return owner;
}

Value emit_c_lower_lambda(EmitCContext *ctx, Expression *expression, Type expected,
                          const char *strong_owner_name,
                          const char **environment_out,
                          const char **owner_entry_out) {
    StructType *callable = struct_for_type(base_value_type(expected));
    if (expression->lambda->isolate_body)
        fail("isolate requires a strong or embedded Isolate<T> owner");
    if (expression->lambda->task_body)
        fail("async requires a strong or embedded Task<T> owner");
    if (!callable || !callable->callable_type)
        fail("closure literal requires an expected callable type");
    const char *environment = lower_environment(ctx, expression, callable, strong_owner_name, owner_entry_out);
    if (environment_out)
        *environment_out = environment;
    const char *slot = strong_owner_name ? emit_c_name("vo_v_", strong_owner_name) :
                       emit_c_format("vo_lambda_callable_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = (%s){.target = vo_weak_from_owner((VoObject *)%s), "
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
        parent_target = emit_c_format("(VoObject *)%s", emit_c_name("vo_v_", parent->name));
    } else {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, field_expression->left,
                                              parent->class_type, parent->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        parent_target = emit_c_format("vo_target_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", parent_target, held);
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
            emit_c_struct_helper(field->callable_signature->type, "vo_struct_take_"),
            callback_slot);
    fprintf(ctx->output, "    vo_cleanup_to(&%s);\n", owner);
    fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", owner);
    fprintf(ctx->output, "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
            parent_target, parent_field, environment);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, boundary);
    ctx->this_live = 0;
    return (Value){"(void)0", VOID};
}

