#include "parser_internal.h"
#include <stdio.h>
#include <string.h>

static unsigned lambda_count;

void parser_arguments(Parser *p, Expression *call, int depth) {
    Expression **tail = &call->arguments;
    if (!take(p, ")")) {
        for (;;) {
            const char *label = NULL;
            if (p->token.kind == NAME) {
                Parser next = *p;
                advance(&next);
                if (equal(next.token.text, "=")) {
                    label = p->token.text;
                    *p = next;
                    advance(p);
                } else {
                    locate(p->token);
                }
            }
            *tail = parse_expression(p, 1, depth + 1);
            (*tail)->argument_label = label;
            tail = &(*tail)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
}

static void parse_interpolations(Parser *p, Expression *expression) {
    const char *cursor = expression->token.text + 1;
    const char *end = cursor + strlen(cursor) - 1;
    Expression **tail = &expression->arguments;
    while (cursor < end) {
        if (*cursor == '\\' && cursor + 1 < end) {
            cursor += 2;
        } else if (cursor[0] == '$' && cursor[1] == '{') {
            Parser embedded = *p;
            if (++embedded.interpolation_depth > 256)
                fail("interpolation nesting limit exceeded");
            embedded.rest = cursor + 2;
            embedded.line = expression->token.line;
            advance(&embedded);
            *tail = parse_expression(&embedded, 1, 0);
            if (!equal(embedded.token.text, "}"))
                fail("expected '}' after template expression");
            (*tail)->interpolation_end = embedded.rest;
            tail = &(*tail)->next;
            cursor = embedded.rest;
        } else {
            cursor++;
        }
    }
    locate(p->token);
}

static int precedence(const char *operator) {
    if (equal(operator, "??"))
        return COALESCE_PRECEDENCE;
    if (equal(operator, "||"))
        return 2;
    if (equal(operator, "&&"))
        return 3;
    if (equal(operator, "|"))
        return 4;
    if (equal(operator, "^"))
        return 5;
    if (equal(operator, "&"))
        return 6;
    if (equal(operator, "==") || equal(operator, "!="))
        return 7;
    if (operator[0] == '<' || operator[0] == '>' || equal(operator, "as") ||
        equal(operator, "is"))
        return 8;
    if (equal(operator, "+") || equal(operator, "-"))
        return 9;
    if (equal(operator, "x") || equal(operator, ":") || equal(operator, "%"))
        return 10;
    return 0;
}

int parser_starts_lambda(Parser *p) {
    Parser probe = *p;
    if (!take(&probe, "("))
        return 0;
    if (!take(&probe, ")")) {
        for (;;) {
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
    return equal(probe.token.text, "{");
}

static Function *parse_lambda(Parser *p, int task) {
    Function *function = allocate(sizeof(*function));
    Token name = p->token;
    char *symbol = allocate(32);
    snprintf(symbol, 32, "__vo_lambda_%u", ++lambda_count);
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
    Expression *expression = allocate(sizeof(*expression));
    if (depth > 256)
        fail("expression nesting limit exceeded");
    expression->token = p->token;
    if (take(p, "await")) {
        expression->kind = AWAIT;
        expression->left = parse_expression(p, PREFIX_PRECEDENCE, depth + 1);
    } else if (take(p, "transfer")) {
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
        if (equal(p->token.text, "Isolate"))
            fail("Isolate<T> requires an isolate initializer");
        if (equal(p->token.text, "Task"))
            fail("Task<T> requires an async initializer");
        expression->token = parser_object_type(p, &expression->list_type, &expression->runtime_type);
        require(p, "(");
        parser_arguments(p, expression, depth);
    } else if (equal(p->token.text, "async") || equal(p->token.text, "isolate") || parser_starts_lambda(p)) {
        expression->kind = LAMBDA;
        expression->lambda = parse_lambda(p, equal(p->token.text, "async") || equal(p->token.text, "isolate"));
    } else if (take(p, "(")) {
        expression = parse_expression(p, 1, depth + 1);
        require(p, ")");
    } else if (p->token.kind == NUMBER || p->token.kind == STRING ||
               p->token.kind == CHARACTER ||
               p->token.kind == TEMPLATE || equal(p->token.text, "true") ||
               equal(p->token.text, "false") || equal(p->token.text, "null")) {
        expression->kind = LITERAL;
        if (expression->token.kind == TEMPLATE)
            parse_interpolations(p, expression);
        advance(p);
    } else {
        int adjacent_type_arguments = p->rest[0] == '<';
        if (!take(p, "this")) {
            expression->token = parser_symbol(p);
            expression->token.qualified = selective_module(p->unit, expression->token.text);
        }
        expression->kind = VARIABLE;
        if (adjacent_type_arguments && parser_starts_generic_type_receiver(p))
            expression->token = parser_generic_suffix(p, expression->token);
        else if (adjacent_type_arguments && parser_starts_type_arguments(p))
            parser_type_arguments(p, expression);
        else if (adjacent_type_arguments && parser_starts_bound_method_type_arguments(p))
            expression->type_arguments = parser_type_list(p, 0);
        if (take(p, "(")) {
            Expression *callee = expression;
            expression = allocate(sizeof(*expression));
            expression->kind = CALL;
            expression->unsafe_context = p->unsafe_depth != 0;
            expression->token = callee->token;
            expression->token.qualified = selective_module(p->unit, expression->token.text);
            expression->left = callee;
            parser_arguments(p, expression, depth);
        }
    }
    for (int operators = 0;;) {
        for (int count = 0; equal(p->token.text, ".") || equal(p->token.text, "?.") ||
                            equal(p->token.text, "["); count++) {
            Expression *field = allocate(sizeof(*field));
            if (count == 256)
                fail("field access nesting limit exceeded");
            Parser optional_call = *p;
            int is_optional_call = 0;
            if (equal(p->token.text, "?."))
                advance(&optional_call);
            is_optional_call = equal(optional_call.token.text, "(");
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
                int adjacent_type_arguments = p->rest[0] == '<';
                field->token = parser_symbol(p);
                Module *module = NULL;
                if (!field->weak_access && expression->kind == VARIABLE)
                    module = imported_module(expression->token.unit, expression->token.text);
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
                        field->type_arguments = parser_type_list(p, 0);
                }
                if (take(p, "(")) {
                    field->kind = module ? CALL : METHOD;
                    field->unsafe_context = p->unsafe_depth != 0;
                    if (module) {
                        field->token.qualified = module;
                        field->left = NULL;
                    } else if (equal(field->token.text, "copyUtf8Z") || equal(field->token.text, "writeUtf8")) {
                        Token builtin = field->token;
                        builtin.text = "native";
                        module_builtin(builtin);
                    }
                    parser_arguments(p, field, depth);
                } else if (module && !field->type_arguments && equal(p->token.text, ".")) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                } else if (module) {
                    field->kind = VARIABLE;
                    field->token.qualified = module;
                    field->left = NULL;
                }
            }
            expression = field;
        }
        int level = precedence(p->token.text);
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
        advance(p);
        if (cast || type_test) {
            Token location = binary->token;
            if (cast)
                binary->cast_nullable = take(p, "?");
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
        } else {
            /* Only ?? admits another operator at the same level on its right. */
            int right_minimum = level == COALESCE_PRECEDENCE ? level : level + 1;
            if (level == COALESCE_PRECEDENCE && equal(p->token.text, "throw")) {
                /* Keep throw() and bare references to a function named throw valid. */
                Parser next = *p;
                advance(&next);
                if ((next.token.kind == NAME && !precedence(next.token.text)) ||
                    next.token.kind == NUMBER || next.token.kind == STRING ||
                    next.token.kind == CHARACTER || next.token.kind == TEMPLATE) {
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

