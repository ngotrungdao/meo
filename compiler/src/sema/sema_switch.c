#include "sema_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    SwitchArm *arm;
    const char *constant_key;
    EnumMember *member;
} PatternInfo;

static EnumMember *enum_pattern_member(StructType *enumeration, SwitchPattern *pattern) {
    Expression *value = pattern->constant;
    if (!value || value->kind != FIELD || value->left->kind != VARIABLE)
        return NULL;
    StructType *owner = find_struct(value->left->token);
    if (owner != enumeration)
        return NULL;
    return find_enum_member(enumeration, value->token.text);
}

/* Match the subject's precision without rounding large integers through double.
   Only a literal may appear here. Evaluating a call while preparing all arms
   would run it even when an earlier pattern matches. */
static const char *literal_key(Expression *e, Type type) {
    check_number(e, type);
    int negative = e->kind == NEGATE && equal(e->token.text, "-");
    if (negative) e = e->left;
    if (e->kind != LITERAL || e->arguments || (negative && e->token.kind != NUMBER)) {
        locate(e->token);
        fail("switch case requires a literal or enum member");
    }
    const char *text = e->token.text;
    if (e->token.kind == STRING || e->token.kind == TEMPLATE) {
        const char *end = text + strlen(text) - 1;
        char *key = allocate(strlen(text));
        char *out = key;
        ++text;
        while (text < end) *out++ = (char)string_literal_byte(&text, end);
        *out = 0;
        return key;
    }
    if (e->token.kind == CHARACTER) {
        char *key = allocate(16);
        snprintf(key, 16, "%u", (unsigned)character_literal_value(text));
        return key;
    }
    if (e->token.kind != NUMBER) return text;
    if (is_float_type(type)) {
        double value = type == FLOAT32 ? (double)strtof(text, NULL) : strtod(text, NULL);
        char *key = allocate(64);
        snprintf(key, 64, "%.17g", negative && value != 0 ? -value : value);
        return key;
    }
    while (*text == '0' && text[1]) ++text;
    if (!negative || equal(text, "0")) return text;
    char *key = allocate(strlen(text) + 2);
    key[0] = '-';
    strcpy(key + 1, text);
    return key;
}

static int pattern_covers(PatternInfo *prior, PatternInfo *current) {
    SwitchPattern *left = prior->arm->pattern, *right = current->arm->pattern;
    if (left->kind != right->kind)
        return 0;
    if (left->kind == SWITCH_NULL)
        return 1;
    if (left->kind == SWITCH_TYPE)
        return same_declaration_name(left->type_name, right->type_name);
    if (prior->member)
        return prior->member->value == current->member->value;
    return left->kind == SWITCH_CONSTANT && equal(prior->constant_key, current->constant_key);
}

void validate_switch(Expression *source, SwitchArm *arms, int expression_switch) {
    Type raw = expression_storage_type(source);
    Type type = base_value_type(raw);
    int object = type == OBJECT || type == WEAK || type == EMBEDDED;
    Class *owner = NULL;
    if (object) {
        Binding *binding = object_binding(source);
        if (!binding->list_type) owner = binding->class_type;
    }
    StructType *layout = object ? NULL : struct_for_type(type);
    StructType *enumeration = layout && layout->enum_type ? layout : NULL;
    int optional = optional_slot(source, raw);
    size_t count = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next) ++count;
    PatternInfo *plans = allocate((count + 1) * sizeof(*plans));
    plans[count] = (PatternInfo){0};
    int has_default = 0, has_null = 0, has_true = 0, has_false = 0;
    PatternInfo *plan = plans;
    for (SwitchArm *arm = arms; arm; arm = arm->next, ++plan) {
        *plan = (PatternInfo){.arm = arm};
        SwitchPattern *pattern = arm->pattern;
        if (pattern->constant) locate(pattern->constant->token);
        else if (pattern->kind == SWITCH_TYPE) locate(pattern->type_name);
        if (has_default)
            fail("switch default arm must be last");
        if (pattern->kind == SWITCH_DEFAULT) {
            has_default = 1;
            continue;
        }
        if (pattern->kind == SWITCH_NULL) {
            if (!object && !optional)
                fail("null pattern requires a nullable value or object reference");
            if (has_null)
                fail("duplicate null pattern");
            has_null = 1;
        } else if (pattern->kind == SWITCH_TYPE) {
            if (!object || !owner)
                fail("runtime type pattern requires a class reference");
            Class *matched = require_class(pattern->type_name);
            if (!runtime_types_overlap(matched, owner))
                fail("type pattern '%s' cannot match '%s'",
                     matched->name.text, owner->name.text);
        } else {
            if (object)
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
                plan->constant_key = literal_key(pattern->constant, type);
                if (equal(pattern->constant->token.text, "true"))
                    has_true = 1;
                else if (equal(pattern->constant->token.text, "false"))
                    has_false = 1;
            }
        }
        for (PatternInfo *prior = plans; prior != plan; ++prior)
            if (pattern_covers(prior, plan))
                fail("duplicate switch pattern");
    }

    if (arms) arms->exhaustive = has_default || enumeration ||
        (type == BOOL && has_true && has_false && (!optional || has_null));
    if (has_default) return;
    if (enumeration) {
        if (enumeration->flags_type)
            fail("flags switch requires a default arm");
        const char *form = expression_switch ? "expression" : "statement";
        for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
            PatternInfo *item = plans;
            while (item->arm && item->member != member) ++item;
            if (!item->arm)
                fail("non-exhaustive switch %s for enum '%s'", form, enumeration->name.text);
        }
        if (optional && !has_null)
            fail("nullable enum switch %s must include 'case null'", form);
    } else if (expression_switch) {
        if (object || type != BOOL)
            fail("switch expression requires a default arm");
        if (!has_true || !has_false || (optional && !has_null))
            fail("non-exhaustive bool switch expression");
    }
}
