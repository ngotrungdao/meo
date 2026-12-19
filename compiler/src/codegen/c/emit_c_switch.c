#include "emit_c_switch.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static EnumMember *enum_pattern_member(StructType *enumeration, SwitchPattern *pattern) {
    Expression *value = pattern->constant;
    if (!value || value->kind != FIELD || value->left->kind != VARIABLE)
        return NULL;
    StructType *owner = find_struct(value->left->token);
    if (owner != enumeration)
        return NULL;
    return find_enum_member(enumeration, value->token.text);
}

static int struct_pattern_irrefutable(SwitchPattern *pattern, StructType *structure) {
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (binding->nested &&
            (has_nullable_storage(field->type) ||
             !struct_pattern_irrefutable(binding->nested,
                                         struct_for_type(base_value_type(field->type)))))
            return 0;
    }
    return 1;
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

static int switch_constant_same(StructType *enumeration, SwitchPattern *left,
                                SwitchPattern *right, StructType *structure) {
    if (left->kind != right->kind)
        return 0;
    if (left->kind == SWITCH_NULL)
        return 1;
    if (left->kind == SWITCH_TYPE)
        return token_module(left->type_name) == token_module(right->type_name) &&
               equal(left->type_name.text, right->type_name.text);
    if (left->kind == SWITCH_STRUCT) {
        StructType *a = find_struct(left->type_name);
        StructType *b = find_struct(right->type_name);
        return a && a == b && struct_pattern_covers(left, right, structure);
    }
    if (left->kind != SWITCH_CONSTANT)
        return 0;
    EnumMember *a = enum_pattern_member(enumeration, left);
    EnumMember *b = enum_pattern_member(enumeration, right);
    if (a || b)
        return a && b && a->value == b->value;
    return left->constant->kind == right->constant->kind &&
           left->constant->token.kind == right->constant->token.kind &&
           equal(left->constant->token.text, right->constant->token.text);
}

int emit_c_has_default_pattern(SwitchArm *arms) {
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        if (arm->pattern->kind == SWITCH_DEFAULT)
            return 1;
    return 0;
}

static void validate_struct_pattern(SwitchPattern *pattern, StructType *structure) {
    StructType *matched = find_struct(pattern->type_name);
    if (!structure || !matched || matched != structure || matched->enum_type)
        fail("struct pattern type does not match the switch value");
    require_visible(pattern->type_name, matched->exported);
    Binding *field = structure->fields;
    SwitchBinding *binding = pattern->bindings;
    for (; field && binding; field = field->next, binding = binding->next) {
        if (binding->nested)
            validate_struct_pattern(binding->nested, struct_for_type(base_value_type(field->type)));
        else if (!equal(binding->name.text, "_")) {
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

void emit_c_validate_switch_patterns(SwitchArm *arms, SwitchSubject subject,
                                     StructType *enumeration, StructType *structure,
                                     int expression_switch) {
    int has_default = 0, has_null = 0, has_true = 0, has_false = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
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
            } else if (pattern->constant->kind == LITERAL) {
                if (equal(pattern->constant->token.text, "true"))
                    has_true = 1;
                else if (equal(pattern->constant->token.text, "false"))
                    has_false = 1;
            }
        }
        for (SwitchArm *prior = arms; prior != arm; prior = prior->next)
            if (switch_constant_same(enumeration, prior->pattern, pattern, structure))
                fail("duplicate switch pattern");
    }

    if (enumeration && enumeration->flags_type && !has_default)
        fail("flags switch requires a default arm");
    if (expression_switch && !has_default) {
        if (enumeration) {
            for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
                int found = 0;
                for (SwitchArm *arm = arms; arm; arm = arm->next)
                    if (enum_pattern_member(enumeration, arm->pattern) == member)
                        found = 1;
                if (!found)
                    fail("non-exhaustive switch expression for enum '%s'", enumeration->name.text);
            }
            if (subject.value.present && !has_null)
                fail("nullable enum switch expression must include 'case null'");
        } else if (!subject.is_object && subject.value.type == BOOL) {
            if (!has_true || !has_false || (subject.value.present && !has_null))
                fail("non-exhaustive bool switch expression");
        } else {
            fail("switch expression requires a default arm");
        }
    } else if (!expression_switch && !has_default && enumeration) {
        for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
            int found = 0;
            for (SwitchArm *arm = arms; arm; arm = arm->next)
                if (enum_pattern_member(enumeration, arm->pattern) == member)
                    found = 1;
            if (!found)
                fail("non-exhaustive switch statement for enum '%s'", enumeration->name.text);
        }
        if (subject.value.present && !has_null)
            fail("nullable enum switch statement must include 'case null'");
    }
}

SwitchSubject emit_c_switch_subject(EmitCContext *ctx, Expression *expression) {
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
        subject.target = emit_c_format("vo_switch_target_%u", (unsigned)++ctx->temporary_id);
        fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n",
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

SwitchPlan *emit_c_prepare_switch(EmitCContext *ctx, SwitchArm *arms, SwitchSubject subject,
                                  StructType *enumeration, StructType *structure) {
    size_t count = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = allocate((count ? count : 1) * sizeof(*plans));
    size_t index = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next, index++) {
        SwitchPattern *pattern = arm->pattern;
        plans[index].arm = arm;
        if (pattern->kind == SWITCH_DEFAULT)
            continue;
        if (pattern->kind == SWITCH_NULL) {
            plans[index].condition = subject.is_object ?
                emit_c_format("(%s == NULL)", subject.target) :
                emit_c_format("!(%s)", subject.value.present);
        } else if (pattern->kind == SWITCH_TYPE) {
            Class *matched = require_class(pattern->type_name);
            plans[index].class_type = matched;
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
            const char *slot = emit_c_name("vo_v_", binding->name.text);
            if (field->type == WEAK || field->type == EMBEDDED) {
                fprintf(ctx->output, "    VoWeakControl *%s = %s(%s);\n", slot,
                        field->type == WEAK ? "vo_weak_copy" : "vo_weak_from_owner", field_code);
                emit_c_lowering_track_weak(ctx, slot);
                bind(binding->name.text, WEAK);
                locals->class_type = field->class_type;
                locals->list_type = field->list_type;
                continue;
            }
            Value copy = emit_c_lowering_read_storage(ctx, field->type, field_code);
            fprintf(ctx->output, "    %s %s = %s;\n", emit_c_type(field->type), slot,
                    emit_c_lowering_storage_code(copy, field->type, 1));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, slot, field->type);
            bind(binding->name.text, field->type);
        }
    }
}

void emit_c_switch_bindings(EmitCContext *ctx, SwitchPlan *plan, SwitchSubject subject) {
    SwitchPattern *pattern = plan->arm->pattern;
    if (pattern->kind == SWITCH_TYPE && pattern->binding.text) {
        const char *slot = emit_c_name("vo_v_", pattern->binding.text);
        fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n", slot, subject.weak);
        emit_c_lowering_track_weak(ctx, slot);
        bind(pattern->binding.text, WEAK);
        locals->class_type = plan->class_type;
        return;
    }
    if (pattern->kind == SWITCH_STRUCT) {
        emit_struct_pattern_bindings(ctx, pattern, plan->struct_type, subject.value.code);
    }
}

static Type switch_result_type(EmitCContext *ctx, SwitchArm *arms, Type expected) {
    if (expected != INVALID && expected != VOID)
        return expected;
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
        Type type = emit_c_lowering_probe_value_type(ctx, arm->result, INVALID);
        if (type != INVALID && type != VOID)
            return type;
    }
    fail("switch expression arms must produce a value");
    return INVALID;
}

Value emit_c_switch_expression(EmitCContext *ctx, Expression *expression, Type expected) {
    Type result_type = switch_result_type(ctx, expression->switch_arms, expected);
    const char *result = emit_c_format("vo_switch_result_%u", (unsigned)++ctx->temporary_id);
    fprintf(ctx->output, "    %s %s = {0};\n", emit_c_type(result_type), result);
    emit_c_track_storage(ctx->output, &ctx->temporary_id, result, result_type);

    const char *subject_scope = emit_c_lowering_cleanup_mark(ctx);
    SwitchSubject subject = emit_c_switch_subject(ctx, expression->left);
    StructType *enumeration = subject.is_object ? NULL : struct_for_type(subject.value.type);
    if (enumeration && !enumeration->enum_type)
        enumeration = NULL;
    StructType *structure = subject.is_object ? NULL : struct_for_type(subject.value.type);
    if (structure && structure->enum_type)
        structure = NULL;
    emit_c_validate_switch_patterns(expression->switch_arms, subject, enumeration, structure, 1);
    size_t count = 0;
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next)
        count++;
    SwitchPlan *plans = emit_c_prepare_switch(ctx, expression->switch_arms, subject, enumeration, structure);
    int opened = 0;
    for (size_t i = 0; i < count; ++i) {
        SwitchArm *arm = plans[i].arm;
        if (arm->pattern->kind == SWITCH_DEFAULT) {
            fputs(opened ? "    else {\n" : "    {\n", ctx->output);
        } else {
            fprintf(ctx->output, opened ? "    else if (%s) {\n" : "    if (%s) {\n",
                    plans[i].condition);
        }
        opened = 1;
        const char *arm_scope = emit_c_lowering_cleanup_mark(ctx);
        Binding *arm_locals = locals;
        emit_c_switch_bindings(ctx, &plans[i], subject);
        Value value = emit_c_lowering_expect(ctx, arm->result, result_type);
        fprintf(ctx->output, "    %s = %s;\n", result, emit_c_lowering_storage_code(value, result_type, 1));
        emit_c_lowering_cleanup_to(ctx, arm_scope);
        locals = arm_locals;
        fputs("    }\n", ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, subject_scope);
    Value output_value = emit_c_unpack_storage((Value){result, result_type}, NULL);
    if (emit_c_managed_value(output_value.type))
        output_value.owned = 1;
    return output_value;
}

