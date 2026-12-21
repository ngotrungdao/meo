#include "parser_internal.h"
#include <string.h>

static int starts_struct_pattern(Parser *p) {
    if (p->token.kind != NAME)
        return 0;
    Parser lookahead = *p;
    Token name = lookahead.token;
    advance(&lookahead);
    if (take(&lookahead, ".")) {
        Module *module = imported_module(p->unit, name.text);
        if (!module || lookahead.token.kind != NAME)
            return 0;
        name = lookahead.token;
        name.qualified = module;
        advance(&lookahead);
    }
    StructType *structure = find_struct(name);
    return structure && !structure->enum_type && equal(lookahead.token.text, "(");
}

static SwitchPattern *parse_switch_pattern_depth(Parser *p, unsigned depth) {
    if (depth > 256)
        fail("switch pattern nesting limit exceeded");
    SwitchPattern *pattern = allocate(sizeof(*pattern));
    if (take(p, "null")) {
        pattern->kind = SWITCH_NULL;
    } else if (take(p, "is")) {
        pattern->kind = SWITCH_TYPE;
        pattern->type_name = parser_named_type(p);
        if (!equal(p->token.text, ":") && !equal(p->token.text, "=>")) {
            pattern->binding = parser_name(p, 0);
            if (strncmp(pattern->binding.text, "w_", 2) ||
                !pattern->binding.text[2]) {
                locate(pattern->binding);
                fail("object pattern binding '%s' requires a w_ name",
                     pattern->binding.text);
            }
        }
    } else if (starts_struct_pattern(p)) {
        pattern->kind = SWITCH_STRUCT;
        pattern->type_name = parser_named_type(p);
        require(p, "(");
        SwitchBinding **tail = &pattern->bindings;
        if (!take(p, ")")) {
            do {
                SwitchBinding *binding = allocate(sizeof(*binding));
                if (starts_struct_pattern(p)) {
                    binding->nested = parse_switch_pattern_depth(p, depth + 1);
                } else {
                    binding->name = parser_name(p, 0);
                    if (strcmp(binding->name.text, "_") &&
                        ((strncmp(binding->name.text, "v_", 2) && strncmp(binding->name.text, "w_", 2)) ||
                         !binding->name.text[2])) {
                        locate(binding->name);
                        fail("struct pattern binding '%s' requires a v_ name or '_'",
                             binding->name.text);
                    }
                }
                *tail = binding;
                tail = &binding->next;
            } while (take(p, ","));
            require(p, ")");
        }
    } else {
        pattern->kind = SWITCH_CONSTANT;
        pattern->constant = parse_expression(p, PREFIX_PRECEDENCE, 0);
    }
    return pattern;
}

static SwitchPattern *parse_switch_pattern(Parser *p) {
    return parse_switch_pattern_depth(p, 0);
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

