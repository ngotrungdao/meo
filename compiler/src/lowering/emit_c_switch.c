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
    const char *constant_key;
    EnumMember *member;
    StructType *struct_type;
} SwitchPlan;

static EnumMember *enum_pattern_member(StructType *enumeration, SwitchPattern *pattern) {
    Expression *value = pattern->constant;
    if (!value || value->kind != FIELD || value->left->kind != VARIABLE)
        return NULL;
    StructType *owner = find_struct(value->left->token);
    if (owner != enumeration)
        return NULL;
    return find_enum_member(enumeration, value->token.text);
}

static int struct_pattern_covers(SwitchPattern *prior, SwitchPattern *current,
                                 StructType *structure) {
    Binding *field = structure->fields;
    SwitchBinding *left = prior->bindings, *right = current->bindings;
    for (; field && left && right; field = field->next, left = left->next, right = right->next) {
        if (!left->nested)
            continue;
        StructType *nested = struct_for_type(base_value_type(field->type));
        if (!right->nested) {
            if (has_nullable_storage(field->type) ||
                !struct_pattern_irrefutable(left->nested, nested))
                return 0;
        } else if (!struct_pattern_covers(left->nested, right->nested, nested)) {
            return 0;
        }
    }
    return 1;
}

/* Match the subject's precision without rounding large integers through double.
   Only a literal may appear here. Evaluating a call while preparing all arms
   would run it even when an earlier pattern matches. */
static const char *literal_key(Expression *e, Type type) {
    int negative = e->kind == NEGATE && equal(e->token.text, "-");
    if (negative) e = e->left;
    if (e->kind != LITERAL || e->arguments || (negative && e->token.kind != NUMBER)) {
        locate(e->token);
        fail("switch case requires a literal or enum member");
    }
    const char *text = e->token.text;
    if (e->token.kind == STRING || e->token.kind == TEMPLATE)
        return emit_c_quoted_text(text + 1, text + strlen(text) - 1);
    if (e->token.kind == CHARACTER)
        return emit_c_character_literal(text);
    if (e->token.kind != NUMBER) return text;
    if (is_float_type(type)) {
        double value = type == FLOAT32 ? (double)strtof(text, NULL) : strtod(text, NULL);
        return emit_c_format("%.17g", negative && value != 0 ? -value : value);
    }
    while (*text == '0' && text[1]) ++text;
    return negative && !equal(text, "0") ? emit_c_format("-%s", text) : text;
}

static int pattern_covers(SwitchPlan *prior, SwitchPlan *current, StructType *structure) {
    SwitchPattern *left = prior->arm->pattern, *right = current->arm->pattern;
    if (left->kind != right->kind)
        return 0;
    if (left->kind == SWITCH_NULL)
        return 1;
    if (left->kind == SWITCH_TYPE)
        return same_declaration_name(left->type_name, right->type_name);
    if (left->kind == SWITCH_STRUCT) {
        StructType *a = find_struct(left->type_name);
        StructType *b = find_struct(right->type_name);
        return a && a == b && struct_pattern_covers(left, right, structure);
    }
    if (prior->member)
        return prior->member->value == current->member->value;
    return left->kind == SWITCH_CONSTANT && equal(prior->constant_key, current->constant_key);
}

static void validate_struct_pattern(SwitchPattern *pattern, StructType *structure) {
    StructType *matched = find_struct(pattern->type_name);
    if (!structure || !matched || matched != structure || matched->enum_type)
        fail("struct pattern type does not match the switch value");
    require_visible(pattern->type_name, matched->exported);
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (!binding->nested && equal(binding->name.text, "_"))
            continue;
        require_struct_field_access(structure, field);
        if (binding->nested)
            validate_struct_pattern(binding->nested, struct_for_type(base_value_type(field->type)));
        else {
            int reference = field->type == WEAK || field->type == EMBEDDED;
            if (binding->name.text[0] != (reference ? 'w' : 'v'))
                fail("struct pattern binding '%s' requires a %c_ name or '_'",
                     binding->name.text, reference ? 'w' : 'v');
        }
    }
    if (field || binding) {
        unsigned field_count = 0;
        for (field = structure->fields; field; field = field->next)
            field_count++;
        fail("struct pattern for '%s' must bind all %u field(s)",
             structure->name.text, field_count);
    }
}

static void emit_c_validate_switch_patterns(SwitchPlan *plans, SwitchArm *arms, SwitchSubject subject,
                                     StructType *enumeration, StructType *structure,
                                     int expression_switch) {
    int has_default = 0, has_null = 0, has_true = 0, has_false = 0;
    SwitchPlan *plan = plans;
    for (SwitchArm *arm = arms; arm; arm = arm->next, ++plan) {
        plan->arm = arm;
        SwitchPattern *pattern = arm->pattern;
        if (has_default)
            fail("switch default arm must be last");
        if (pattern->kind == SWITCH_DEFAULT) {
            has_default = 1;
            continue;
        }
        if (pattern->kind == SWITCH_NULL) {
            if (!subject.is_object && !subject.value.present)
                fail("null pattern requires a nullable value or object reference");
            if (has_null)
                fail("duplicate null pattern");
            has_null = 1;
        } else if (pattern->kind == SWITCH_TYPE) {
            if (!subject.is_object || !subject.class_type)
                fail("runtime type pattern requires a class reference");
            Class *matched = require_class(pattern->type_name);
            if (!is_subclass(matched, subject.class_type) &&
                !is_subclass(subject.class_type, matched))
                fail("type pattern '%s' cannot match '%s'",
                     matched->name.text, subject.class_type->name.text);
        } else if (pattern->kind == SWITCH_STRUCT) {
            validate_struct_pattern(pattern, structure);
        } else {
            if (subject.is_object)
                fail("constant pattern cannot match an object reference");
            if (enumeration) {
                EnumMember *member = enum_pattern_member(enumeration, pattern);
                if (!member) {
                    if (pattern->constant->kind == FIELD && pattern->constant->left->kind == VARIABLE &&
                        find_struct(pattern->constant->left->token) == enumeration)
                        fail("unknown member '%s' of enum '%s'",
                             pattern->constant->token.text, enumeration->name.text);
                    fail("enum switch patterns must name members of '%s'", enumeration->name.text);
                }
                require_visible(pattern->constant->left->token, enumeration->exported);
                plan->member = member;
            } else {
                plan->constant_key = literal_key(pattern->constant, subject.value.type);
                if (equal(pattern->constant->token.text, "true"))
                    has_true = 1;
                else if (equal(pattern->constant->token.text, "false"))
                    has_false = 1;
            }
        }
        for (SwitchPlan *prior = plans; prior != plan; ++prior)
            if (pattern_covers(prior, plan, structure))
                fail("duplicate switch pattern");
    }

    if (has_default) return;
    if (enumeration) {
        if (enumeration->flags_type)
            fail("flags switch requires a default arm");
        const char *form = expression_switch ? "expression" : "statement";
        for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
            SwitchPlan *item = plans;
            while (item->arm && item->member != member) ++item;
            if (!item->arm)
                fail("non-exhaustive switch %s for enum '%s'", form, enumeration->name.text);
        }
        if (subject.value.present && !has_null)
            fail("nullable enum switch %s must include 'case null'", form);
    } else if (expression_switch) {
        if (subject.is_object || subject.value.type != BOOL)
            fail("switch expression requires a default arm");
        if (!has_true || !has_false || (subject.value.present && !has_null))
            fail("non-exhaustive bool switch expression");
    }
}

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

static const char *struct_pattern_condition(SwitchPattern *pattern, StructType *structure,
                                            const char *value, const char *condition) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (!binding->nested)
            continue;
        const char *member = emit_c_format("(%s).%s", value, emit_c_field_name(field));
        if (has_nullable_storage(field->type)) {
            condition = emit_c_format("(%s && (%s).present)", condition, member);
            member = emit_c_format("(%s).value", member);
        }
        condition = struct_pattern_condition(binding->nested,
                                             struct_for_type(base_value_type(field->type)),
                                             member, condition);
    }
    return condition;
}

static SwitchPlan *prepare_switch(EmitCContext *ctx, SwitchArm *arms, SwitchSubject subject,
                                  int expression_switch) {
    StructType *record = subject.is_object ? NULL : struct_for_type(subject.value.type);
    StructType *enumeration = record && record->enum_type ? record : NULL;
    StructType *structure = enumeration ? NULL : record;
    size_t count = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = allocate((count + 1) * sizeof(*plans));
    emit_c_validate_switch_patterns(plans, arms, subject, enumeration, structure, expression_switch);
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
        } else if (pattern->kind == SWITCH_STRUCT) {
            plans[index].struct_type = structure;
            plans[index].condition = struct_pattern_condition(
                pattern, structure, subject.value.code,
                subject.value.present ? subject.value.present : "1");
        } else {
            Value value = emit_c_lowering_expect(ctx, pattern->constant, subject.value.type);
            plans[index].condition = emit_c_value_equality(subject.value, value);
        }
    }
    return plans;
}

static void emit_struct_pattern_bindings(EmitCContext *ctx, SwitchPattern *pattern, StructType *structure,
                                         const char *value) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        const char *field_code = emit_c_format("(%s).%s", value, emit_c_field_name(field));
        if (binding->nested) {
            if (has_nullable_storage(field->type))
                field_code = emit_c_format("(%s).value", field_code);
            emit_struct_pattern_bindings(ctx, binding->nested,
                                         struct_for_type(base_value_type(field->type)), field_code);
        } else if (!equal(binding->name.text, "_")) {
            const char *slot = emit_c_name("meo_v_", binding->name.text);
            if (field->type == WEAK || field->type == EMBEDDED) {
                fprintf(ctx->output, "    MeoWeakControl *%s = %s(%s);\n", slot,
                        field->type == WEAK ? "meo_weak_copy" : "meo_weak_from_owner", field_code);
                emit_c_lowering_track_weak(ctx, slot);
                continue;
            }
            Value copy = emit_c_lowering_read_storage(ctx, field->type, field_code);
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(field->type), slot,
                    emit_c_lowering_storage_code(copy, field->type, 1));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, field->type);
        }
    }
}

static void emit_c_switch_bindings(EmitCContext *ctx, SwitchPlan *plan, SwitchSubject subject) {
    SwitchPattern *pattern = plan->arm->pattern;
    if (pattern->kind == SWITCH_TYPE && pattern->binding.text) {
        const char *slot = emit_c_name("meo_v_", pattern->binding.text);
        fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n", slot, subject.weak);
        emit_c_lowering_track_weak(ctx, slot);
        return;
    }
    if (pattern->kind == SWITCH_STRUCT) {
        emit_struct_pattern_bindings(ctx, pattern, plan->struct_type, subject.value.code);
    }
}

/* Both switch forms evaluate the subject once and own an independent
   cleanup scope for each matched arm, including destructured copies. */
static void emit_switch_arms(EmitCContext *ctx, Expression *source, SwitchArm *arms,
                             Function *function, LoopBoundary *boundary,
                             const char *result, Type result_type) {
    SwitchSubject subject = emit_c_switch_subject(ctx, source);
    SwitchPlan *plans = prepare_switch(ctx, arms, subject, result != NULL);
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

