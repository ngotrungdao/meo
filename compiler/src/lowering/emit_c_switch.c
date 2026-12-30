#include "../codegen/c/emit_c_switch.h"
#include "../codegen/c/emit_c_statement_internal.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
#include "../codegen/c/emit_c_literals.h"
#include <stdlib.h>
#include <string.h>

typedef struct SwitchSubject {
    Value value;
    const char *weak;
    const char *target;
    Class *class_type;
    int is_object;
} SwitchSubject;

typedef struct SwitchPlan {
    SwitchArm *arm;
    const char *condition;
} SwitchPlan;

static SwitchSubject emit_c_switch_subject(EmitCContext *ctx, Expression *expression) {
    SwitchSubject subject = {0};
    Type type = hint(expression);
    if (type == OBJECT || type == WEAK || type == EMBEDDED) {
        Binding *binding = object_binding(expression);
        subject.is_object = 1;
        subject.class_type = binding->list_type ? NULL : binding->class_type;
        subject.weak = emit_c_lowering_temporary(ctx, (Value){
            emit_c_lowering_acquire_weak(ctx, expression, binding->class_type, binding->list_type), WEAK
        }).code;
        emit_c_lowering_track_weak(ctx, subject.weak);
        subject.target = emit_c_format("meo_switch_target_%u", (unsigned)++ctx->temporary_id);
        fprintf(ctx->output, "    MeoObject *%s = meo_weak_target(%s);\n",
                subject.target, subject.weak);
        subject.value.type = WEAK;
        return subject;
    }

    subject.value = emit_c_lowering_lower(ctx, expression, INVALID);
    if (subject.value.type == INVALID || subject.value.type == VOID ||
        subject.value.type == OBJECT || subject.value.type == WEAK ||
        subject.value.type == EMBEDDED)
        fail("switch requires a typed value or object reference");
    subject.value = emit_c_lowering_temporary(ctx, subject.value);
    return subject;
}

static SwitchPlan *prepare_switch(EmitCContext *ctx, SwitchArm *arms, SwitchSubject subject) {
    size_t count = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = allocate((count + 1) * sizeof(*plans));
    size_t next = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        plans[next++] = (SwitchPlan){.arm = arm};
    plans[next] = (SwitchPlan){0};
    for (size_t index = 0; index < count; ++index) {
        SwitchPattern *pattern = plans[index].arm->pattern;
        if (pattern->kind == SWITCH_DEFAULT)
            continue;
        if (pattern->kind == SWITCH_NULL) {
            plans[index].condition = subject.is_object ?
                emit_c_format("(%s == NULL)", subject.target) :
                emit_c_format("!(%s)", subject.value.present);
        } else if (pattern->kind == SWITCH_TYPE) {
            Class *matched = require_class(pattern->type_name);
            plans[index].condition = emit_c_type_match(ctx->output, &ctx->temporary_id, &ctx->interface_casts, subject.target, matched);
        } else {
            Value value = emit_c_lowering_expect(ctx, pattern->constant, subject.value.type);
            plans[index].condition = emit_c_value_equality(subject.value, value);
        }
    }
    return plans;
}

static void emit_c_switch_bindings(EmitCContext *ctx, SwitchPlan *plan, SwitchSubject subject) {
    SwitchPattern *pattern = plan->arm->pattern;
    if (pattern->kind == SWITCH_TYPE && pattern->binding.text) {
        const char *slot = emit_c_name("meo_v_", pattern->binding.text);
        fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n", slot, subject.weak);
        emit_c_lowering_track_weak(ctx, slot);
        return;
    }
}

/* Both switch forms evaluate the subject once and own an independent
   cleanup scope for each matched arm, including weak type bindings. */
static void emit_switch_arms(EmitCContext *ctx, Expression *source, SwitchArm *arms,
                             Function *function, LoopBoundary *boundary,
                             const char *result, Type result_type) {
    SwitchSubject subject = emit_c_switch_subject(ctx, source);
    SwitchPlan *plans = prepare_switch(ctx, arms, subject);
    FlowArms branches = flow_begin_arms(source, arms);
    for (size_t i = 0; plans[i].arm; ++i) {
        SwitchArm *arm = plans[i].arm;
        if (arm->pattern->kind == SWITCH_DEFAULT)
            fputs(i ? "    else {\n" : "    {\n", ctx->output);
        else
            fprintf(ctx->output, i ? "    else if (%s) {\n" : "    if (%s) {\n", plans[i].condition);
        const char *scope = emit_c_lowering_cleanup_mark(ctx);
        flow_enter_arm(&branches, arm->pattern);
        emit_c_switch_bindings(ctx, &plans[i], subject);
        FlowRoutes exits = FLOW_NEXT;
        if (result) {
            Value value = emit_c_lowering_expect(ctx, arm->result, result_type);
            fprintf(ctx->output, "    %s = %s;\n", result, emit_c_lowering_storage_code(value, result_type, 1));
        } else {
            exits = emit_c_lower_sequence(ctx, function, arm->body, boundary);
        }
        emit_c_lowering_cleanup_to(ctx, scope);
        flow_leave_arm(&branches, exits);
        fputs("    }\n", ctx->output);
    }
}

FlowRoutes emit_c_statement_switch(EmitCContext *ctx, Function *function, Statement *s, LoopBoundary *loop_boundary) {
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *label = emit_c_format("meo_switch_end_%u", (unsigned)++ctx->temporary_id);
    LoopBoundary switch_boundary = {
        scope, ctx->active_exception_context, loop_boundary, 0, label, NULL, NULL
    };
    FlowPlan plan = flow_plan_control(s);
    emit_switch_arms(ctx, s->value, s->switch_arms, function, &switch_boundary, NULL, INVALID);
    fprintf(ctx->output, "%s: ;\n", label);
    emit_c_lowering_cleanup_to(ctx, scope);
    return flow_finish_switch(plan);
}

Value emit_c_switch_expression(EmitCContext *ctx, Expression *expression, Type expected) {
    Type result_type = expected != INVALID && expected != VOID ? expected : expression_value_type(expression);
    if (result_type == INVALID || result_type == VOID)
        fail("switch expression arms must produce a value");
    const char *result = emit_c_format("meo_switch_result_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = {0};\n", emit_c_type(result_type), result);
    emit_c_track_storage(ctx->output, &ctx->temporary_id, result, result_type);

    const char *subject_scope = emit_c_lowering_cleanup_mark(ctx);
    emit_switch_arms(ctx, expression->left, expression->switch_arms, NULL, NULL, result, result_type);
    emit_c_lowering_cleanup_to(ctx, subject_scope);
    Value output_value = emit_c_unpack_storage((Value){result, result_type}, NULL);
    if (emit_c_managed_value(output_value.type))
        output_value.owned = 1;
    return output_value;
}

