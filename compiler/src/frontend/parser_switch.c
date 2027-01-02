#include "parser_internal.h"
#include <string.h>

static SwitchPattern *parse_switch_pattern(Parser *p) {
    SwitchPattern *pattern = allocate(sizeof(*pattern));
    if (take(p, "null")) {
        pattern->kind = SWITCH_NULL;
    } else if (take(p, "is")) {
        pattern->kind = SWITCH_TYPE;
        char role = parser_role(p);
        if (role && role != 'w') fail("object pattern requires a weak binding");
        pattern->type_name = parser_named_type(p);
        if (!equal(p->token.text, ":") && !equal(p->token.text, "=>")) {
            pattern->binding = parser_symbol(p);
            if (role != 'w') {
                locate(pattern->binding);
                fail("object pattern binding '%s' requires 'weak'",
                     pattern->binding.text);
            }
        }
    } else {
        pattern->kind = SWITCH_CONSTANT;
        pattern->constant = parse_expression(p, PREFIX_PRECEDENCE, 0);
    }
    return pattern;
}

SwitchArm *parser_switch_arms(Parser *p, int expression, int depth) {
    SwitchArm *arms = NULL;
    SwitchArm **tail = &arms;
    require(p, "{");
    while (!take(p, "}")) {
        SwitchArm *arm = allocate(sizeof(*arm));
        if (take(p, "case")) {
            arm->pattern = parse_switch_pattern(p);
        } else if (take(p, "default")) {
            arm->pattern = allocate(sizeof(*arm->pattern));
            arm->pattern->kind = SWITCH_DEFAULT;
        } else {
            fail("expected 'case', 'default', or '}' in switch");
        }
        if (expression) {
            require(p, "=>");
            arm->result = parse_expression(p, 1, depth + 1);
            if (!take(p, ",") && !equal(p->token.text, "}"))
                fail("expected ',' or '}' after switch expression arm");
        } else {
            require(p, ":");
            Statement **statement = &arm->body;
            while (!equal(p->token.text, "}") && !equal(p->token.text, "case") &&
                   !equal(p->token.text, "default")) {
                *statement = parser_statement(p, depth + 1);
                statement = &(*statement)->next;
            }
        }
        *tail = arm;
        tail = &arm->next;
    }
    return arms;
}

