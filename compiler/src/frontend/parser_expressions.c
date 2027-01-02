#include "parser_internal.h"
#include <stdio.h>
#include <string.h>


void parser_arguments(Parser *p, Expression *call, int depth) {
    Expression **tail = &call->arguments;
    if (!take(p, ")")) {
        for (;;) {
            const char *label = NULL;
            Token *label_token = NULL;
            if (p->token.kind == NAME) {
                Parser next = *p;
                advance(&next);
                if (equal(next.token.text, "=")) {
                    label = p->token.text;
                    /* Diagnostics use the label span even without an IDE observer. */
                    label_token = allocate(sizeof(*label_token));
                    *label_token = parser_symbol(p);
                    require(p, "=");
                } else {
                    locate(p->token);
                }
            }
            *tail = parse_expression(p, 1, depth + 1);
            (*tail)->argument_label = label;
            (*tail)->argument_label_token = label_token;
            tail = &(*tail)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
        }
    }
}

static void parse_interpolations(Parser *p, Expression *expression) {
    const char *cursor = expression->token.text + 1;
    const char *start = cursor;
    const char *end = cursor + strlen(cursor) - 1;
    Expression **tail = &expression->arguments;
    while (cursor < end) {
        if (*cursor == '\\' && cursor + 1 < end) {
            cursor += 2;
        } else if (cursor[0] == '$' && cursor[1] == '{') {
            if (cursor != start) expression->template_literal = 1;
            Parser embedded = *p;
            if (++embedded.interpolation_depth > 256)
                fail("interpolation nesting limit exceeded");
            embedded.rest = cursor + 2;
            /* Keep interpolation_end in the copied spelling for emission,
               but translate every embedded token back to its source. */
            embedded.base = expression->token.text;
            embedded.base_offset = expression->token.range.begin;
            embedded.file = expression->token.range.file;
            embedded.line = expression->token.line;
            advance(&embedded);
            *tail = parse_expression(&embedded, 1, 0);
            if (!equal(embedded.token.text, "}"))
                fail("expected '}' after template expression");
            (*tail)->interpolation_end = embedded.rest;
            tail = &(*tail)->next;
            cursor = embedded.rest;
            start = cursor;
        } else {
            cursor++;
        }
    }
    if (cursor != start) expression->template_literal = 1;
    locate(p->token);
}

static int adjacent_arguments(Parser *p, Token name) {
    if (!equal(p->token.text, "<")) return 0;
    if (name.range.end == p->token.range.begin) return 1;
    /* An ordinary name may be a comparison operand. Only diagnose a
       complete call shape starting with a reserved scalar type. */
    Parser probe = *p;
    advance(&probe);
    int scalar = type_of(probe.token.text) != INVALID;
    locate(p->token);
    if (scalar && parser_starts_type_arguments(p))
        syntax_error(p->token, "explicit type arguments must touch the name before '<'");
    return 0;
}

static int literal_token(Token t) {
    return t.kind == NUMBER || t.kind == STRING || t.kind == CHARACTER || t.kind == TEMPLATE ||
           equal(t.text, "true") || equal(t.text, "false") || equal(t.text, "null");
}

int parser_starts_lambda(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "("))
        return 0;
    if (!take(&probe, ")")) {
        for (;;) {
            parser_role(&probe);
            if (!parser_skip_type(&probe) || probe.token.kind != NAME)
                return 0;
            advance(&probe);
            if (take(&probe, ")"))
                break;
            if (!take(&probe, ","))
                return 0;
        }
    }
    locate(p->token);
    return equal(probe.token.text, "{") || equal(probe.token.text, "=>");
}

static Function *parse_lambda(Parser *p, int task) {
    Function *function = allocate(sizeof(*function));
    Token name = p->token;
    char *symbol = allocate(32);
    snprintf(symbol, 32, "__meo_lambda_%u", ++meo_context->lambda_count);
    name.kind = NAME;
    name.text = symbol;
    function->name = name;
    function->type = INVALID;
    unsigned unsafe_depth = p->unsafe_depth;
    p->unsafe_depth = 0;
    if (task) {
        function->task_body = 1;
        function->isolate_body = take(p, "isolate");
        if (!function->isolate_body)
            require(p, "async");
        function->body = parser_block(p, 0);
    } else {
        parser_function_body(p, function, 0);
    }
    p->unsafe_depth = unsafe_depth;
    return function;
}

Expression *parse_expression(Parser *p, int minimum, int depth) {
    SourceRange range = p->token.range;
    Expression *expression = allocate(sizeof(*expression));
    if (depth > 256)
        fail("expression nesting limit exceeded");
    expression->token = p->token;
    if (take(p, "&")) {
        expression->kind = PROJECT_WEAK;
        expression->left = parse_expression(p, PREFIX_PRECEDENCE, depth + 1);
    } else if (take(p, "await")) {
        expression->kind = AWAIT;
        expression->left = parse_expression(p, PREFIX_PRECEDENCE, depth + 1);
    } else if (take(p, "transfer")) {
        if (!p->unsafe_depth) {
            locate(expression->token);
            fail("transfer requires an unsafe block");
        }
        expression->kind = TRANSFER;
        expression->left = parse_expression(p, PREFIX_PRECEDENCE, depth + 1);
    } else if (take(p, "-") || take(p, "~") || take(p, "!")) {
        expression->kind = equal(expression->token.text, "!") ? LOGICAL_NOT : NEGATE;
        expression->left = parse_expression(p, PREFIX_PRECEDENCE, depth + 1);
    } else if (take(p, "switch")) {
        expression->kind = SWITCH_EXPRESSION;
        require(p, "(");
        expression->left = parse_expression(p, 1, depth + 1);
        require(p, ")");
        expression->switch_arms = parser_switch_arms(p, 1, depth);
    } else if (take(p, "new")) {
        expression->kind = NEW_OBJECT;
        expression->unsafe_context = p->unsafe_depth != 0;
        parser_require_constructible_name(p);
        expression->token = parser_object_type(p, &expression->list_type, &expression->runtime_type);
        require(p, "(");
        parser_arguments(p, expression, depth);
    } else if (equal(p->token.text, "async") || equal(p->token.text, "isolate") || parser_starts_lambda(p)) {
        expression->kind = LAMBDA;
        expression->lambda = parse_lambda(p, equal(p->token.text, "async") || equal(p->token.text, "isolate"));
    } else if (take(p, "(")) {
        expression = parse_expression(p, 1, depth + 1);
        require(p, ")");
    } else if (literal_token(p->token)) {
        expression->kind = LITERAL;
        if (expression->token.kind == TEMPLATE)
            parse_interpolations(p, expression);
        advance(p);
    } else {
        if (take(p, "super")) {
            if (!equal(p->token.text, "?.")) fail("base method calls require super?.method(...)");
            expression->base_call = 1;
            expression->token.text = "this";
        } else if (!take(p, "this")) {
            expression->token = parser_symbol(p);
            expression->token.qualified = selective_module(p->unit, expression->token.text);
        }
        expression->kind = VARIABLE;
        int adjacent_type_arguments = adjacent_arguments(p, expression->token);
        if (adjacent_type_arguments && parser_starts_generic_type_receiver(p))
            expression->token = parser_generic_suffix(p, expression->token);
        else if (adjacent_type_arguments && parser_starts_type_arguments(p))
            parser_type_arguments(p, expression);
        else if (adjacent_type_arguments && parser_starts_bound_method_type_arguments(p))
            expression->type_arguments = parser_type_list(p, 0);
        expression->range = consumed(p, range);
        if (take(p, "(")) {
            Expression *callee = expression;
            expression = allocate(sizeof(*expression));
            expression->kind = CALL;
            expression->unsafe_context = p->unsafe_depth != 0;
            expression->token = callee->token;
            expression->left = callee;
            parser_arguments(p, expression, depth);
        }
    }
    for (int operators = 0;;) {
        for (int count = 0; equal(p->token.text, ".") || equal(p->token.text, "?.") ||
                            equal(p->token.text, "["); count++) {
            expression->range = consumed(p, range);
            Expression *field = allocate(sizeof(*field));
            if (count == 256)
                fail("field access nesting limit exceeded");
            Parser optional_call = *p;
            int is_optional_call = 0;
            if (equal(p->token.text, "?."))
                advance(&optional_call);
            is_optional_call = equal(optional_call.token.text, "(");
            if (is_optional_call && expression->kind == VARIABLE && expression->base_call)
                fail("super?. requires a method name");
            if (is_optional_call && equal(p->token.text, "?.")) {
                advance(p);
                require(p, "(");
                field->kind = CALL;
                field->unsafe_context = p->unsafe_depth != 0;
                field->token = expression->token;
                field->left = expression;
                field->weak_access = 1;
                parser_arguments(p, field, depth);
                expression = field;
                continue;
            }
            field->kind = FIELD;
            field->left = expression;
            field->token = p->token;
            field->weak_access = take(p, "?.");
            if (take(p, "[")) {
                field->kind = INDEX;
                field->right = parse_expression(p, 1, depth + 1);
                require(p, "]");
            } else {
                if (!field->weak_access)
                    require(p, ".");
                field->token = parser_symbol(p);
                int adjacent_type_arguments = adjacent_arguments(p, field->token);
                Module *module = NULL;
                /* A qualified member cannot start another file-level import lookup. */
                if (!field->weak_access && expression->kind == VARIABLE && !expression->token.qualified)
                    module = resolve_import_qualifier(expression->token.unit, expression->token);
                if (adjacent_type_arguments && module && parser_starts_generic_type_receiver(p)) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                    field->token = parser_generic_suffix(p, field->token);
                    expression = field;
                    continue;
                }
                if (adjacent_type_arguments &&
                    (parser_starts_type_arguments(p) || parser_starts_bound_method_type_arguments(p))) {
                    if (module && parser_starts_type_arguments(p))
                        parser_type_arguments(p, field);
                    else
                        field->type_arguments = parser_type_list(p, 1);
                }
                if (take(p, "(")) {
                    field->kind = module ? CALL : METHOD;
                    field->unsafe_context = p->unsafe_depth != 0;
                    if (module) {
                        field->token.qualified = module;
                        field->left = NULL;
                    }
                    parser_arguments(p, field, depth);
                } else if (module) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                }
            }
            if (expression->kind == VARIABLE && expression->base_call) {
                if (field->kind != METHOD) fail("super?. requires a method call");
                field->base_call = 1;
                expression->base_call = 0;
            }
            expression = field;
        }
        expression->range = consumed(p, range);
        const char *shift = infix_shift(p);
        if (p->token.text[0] && !p->token.text[1] && strchr("+-*/%", *p->token.text) && *p->rest == '=')
            syntax_error(p->token, "arithmetic compound assignment is unsupported");
        int level = infix_precedence(shift ? shift : p->token.text);
        if (level < minimum)
            break;
        if (operators++ == 256)
            fail("expression chain limit exceeded");
        Expression *binary = allocate(sizeof(*binary));
        binary->left = expression;
        int cast = equal(p->token.text, "as");
        int type_test = equal(p->token.text, "is");
        binary->kind = cast ? CAST : type_test ? TYPE_TEST : BINARY;
        binary->token = p->token;
        if (shift) {
            binary->token.text = shift;
            binary->token.range.end = ++p->token.range.end;
            ++p->rest;
        }
        advance(p);
        if (cast || type_test) {
            Token location = binary->token;
            if (cast && equal(p->token.text, "?")) {
                if (location.range.end != p->token.range.begin)
                    syntax_error(p->token, "write 'as?' without whitespace or comments");
                binary->cast_nullable = take(p, "?");
            }
            TypeArgument *argument = parser_current_type_argument(p);
            /* A collection's class_type describes its leaf, never the source. */
            if (argument && argument->list_type) {
                binary->list_type = argument->list_type;
            } else if (argument && argument->type == OBJECT && argument->class_type) {
                binary->token = argument->class_type->name;
                advance(p);
            } else {
                binary->token = parser_object_type(p, &binary->list_type, &binary->runtime_type);
            }
            if (binary->list_type || binary->runtime_type)
                fail("%s target must be a class or interface", cast ? "cast" : "type test");
            binary->token.path = location.path;
            binary->token.line = location.line;
            binary->token.range = location.range;
        } else {
            /* Only ?? admits another operator at the same level on its right. */
            int right_minimum = level == COALESCE_PRECEDENCE ? level : level + 1;
            if (level == COALESCE_PRECEDENCE && equal(p->token.text, "throw")) {
                /* Keep throw() and bare references to a function named throw valid. */
                Parser next = *p;
                advance(&next);
                if ((next.token.kind == NAME && !infix_precedence(next.token.text)) ||
                    literal_token(next.token)) {
                    binary->coalesce_throw_line = p->token.line;
                    *p = next;
                }
            }
            binary->right = parse_expression(p, right_minimum, depth + 1);
        }
        expression = binary;
    }
    return expression;
}

