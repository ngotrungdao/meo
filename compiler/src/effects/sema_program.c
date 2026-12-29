#include "../sema/sema_internal.h"
#include <stdarg.h>
#include <string.h>

/* A stable, read-only projection of the resolved AST. Nothing here transfers
   ownership or turns an expression back into a type question for legality. */
typedef struct ProgramFunctions {
    Function **items;
    size_t count, capacity;
} ProgramFunctions;

typedef struct ProgramVariable {
    const char *name;
    Type type;
    Class *class_type;
    struct ProgramVariable *next;
} ProgramVariable;

#define program_step (meo_context->program_step)
#define program_output (meo_context->program_output)
#define program_entry_path (meo_context->program_entry_path)
#define program_variables (*(ProgramVariable **)&meo_context->program_variables)

static ProgramVariable *program_bind(ProgramVariable *head, const char *name, Type type, Class *class_type) {
    if (!name) return head;
    ProgramVariable *variable = allocate(sizeof(*variable));
    *variable = (ProgramVariable){name, type, class_type, head};
    return variable;
}

static ProgramVariable *program_lookup_variable(const char *name) {
    for (ProgramVariable *variable = program_variables; variable; variable = variable->next)
        if (equal(variable->name, name)) return variable;
    return NULL;
}

static const char *program_format(const char *pattern, ...) {
    va_list arguments;
    char local[512];
    int length;
    char *buffer;
    va_start(arguments, pattern);
    length = vsnprintf(local, sizeof(local), pattern, arguments);
    va_end(arguments);
    if (length < 0) fail("could not format resolved program");
    buffer = allocate((size_t)length + 1);
    if ((size_t)length < sizeof(local)) {
        memcpy(buffer, local, (size_t)length + 1);
        return buffer;
    }
    va_start(arguments, pattern);
    vsnprintf(buffer, (size_t)length + 1, pattern, arguments);
    va_end(arguments);
    return buffer;
}

static const char *program_function_name(Function *function) {
    if (!function) return "-";
    if (function->owner) return program_format("%s.%s", function->owner->name.text, function->name.text);
    return function->name.text ? function->name.text : "<anonymous>";
}

static const char *program_type(Type type) {
    if (type == INVALID) return "<invalid>";
    const char *name = type_name(type);
    return name ? name : "<unknown>";
}

static const char *program_statement_kind(StatementKind kind) {
    static const char *names[] = {
        "DECLARE", "ASSIGN", "RETURN", "INVOKE", "IF", "WHILE", "FOR_IN", "BREAK",
        "CONTINUE", "BLOCK", "SWITCH", "OWN", "OBSERVE", "SUPER", "TRY", "THROW", "RETHROW"
    };
    return kind >= DECLARE && kind <= RETHROW ? names[kind] : "UNKNOWN";
}

static const char *program_expression_kind(ExpressionKind kind) {
    static const char *names[] = {
        "LITERAL", "VARIABLE", "CALL", "NEGATE", "BINARY", "FIELD", "NEW_OBJECT", "INDEX",
        "METHOD", "SWITCH_EXPRESSION", "LAMBDA", "CAST", "TYPE_TEST", "TRANSFER", "AWAIT",
        "LOGICAL_NOT"
    };
    return kind >= LITERAL && kind <= LOGICAL_NOT ? names[kind] : "UNKNOWN";
}

static const char *program_conversion(NativeConversion conversion) {
    switch (conversion) {
    case NATIVE_BUFFER_READ: return "buffer-read";
    case NATIVE_BUFFER_WRITE: return "buffer-write";
    case NATIVE_BOUNDED_COPY: return "bounded-copy";
    default: return "none";
    }
}

static void program_origin(FILE *output, Token token) {
    if (token.path)
        fprintf(output, " origin=%s:%d[%zu,%zu)", token.path, token.line,
                token.range.begin, token.range.end);
    else
        fputs(" origin=<generated>", output);
}

static void program_add_function(ProgramFunctions *list, Function *function) {
    if (!function) return;
    if (!function->name.path || !program_entry_path ||
        strcmp(function->name.path, program_entry_path)) return;
    for (size_t i = 0; i < list->count; ++i)
        if (list->items[i] == function) return;
    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        Function **items = allocate(capacity * sizeof(*items));
        if (list->count) memcpy(items, list->items, list->count * sizeof(*items));
        list->items = items;
        list->capacity = capacity;
    }
    list->items[list->count++] = function;
}

static int program_function_order(Function *left, Function *right) {
    const char *lp = left->name.path ? left->name.path : "";
    const char *rp = right->name.path ? right->name.path : "";
    int path = strcmp(lp, rp);
    if (path) return path;
    if (left->name.line != right->name.line) return left->name.line < right->name.line ? -1 : 1;
    int name = strcmp(left->name.text ? left->name.text : "", right->name.text ? right->name.text : "");
    if (name) return name;
    const char *lo = left->owner ? left->owner->name.text : "";
    const char *ro = right->owner ? right->owner->name.text : "";
    int owner = strcmp(lo, ro);
    if (owner) return owner;
    return strcmp(program_type(left->type), program_type(right->type));
}

static void program_sort_functions(ProgramFunctions *list) {
    for (size_t i = 1; i < list->count; ++i) {
        Function *value = list->items[i];
        size_t j = i;
        while (j && program_function_order(value, list->items[j - 1]) < 0) {
            list->items[j] = list->items[j - 1];
            --j;
        }
        list->items[j] = value;
    }
}

static void program_indent(FILE *output, unsigned depth) {
    while (depth--) fputs("  ", output);
}

static void program_dump_expression(Expression *, unsigned, ProgramFunctions *);

static void program_dump_arguments(Expression *argument, unsigned depth, ProgramFunctions *lambdas) {
    for (; argument; argument = argument->next)
        program_dump_expression(argument, depth, lambdas);
}

static Type program_expression_type(Expression *expression) {
    if (!expression) return INVALID;
    Function *target = sema_effects_expression_target(expression);
    if (!target) target = expression->specialization;
    if (target) return target->type;
    if (expression->kind == FIELD && expression->callable_target)
        return expression->callable_target->type;
    if (expression->callable_target) return expression->callable_target->type;
    if (expression->static_access) return expression->static_access->type;
    if (expression->kind == CALL && equal(expression->token.text, "yield")) return VOID;
    if (expression->kind == LAMBDA)
        return expression->lambda ? expression->lambda->type : INVALID;
    if (expression->kind == VARIABLE) {
        ProgramVariable *variable = program_lookup_variable(expression->token.text);
        return variable ? variable->type : INVALID;
    }
    if (expression->kind == BINARY) {
        if (comparison(expression->token.text) || equal(expression->token.text, "&&") ||
            equal(expression->token.text, "||") || equal(expression->token.text, "??"))
            return BOOL;
        Type left = program_expression_type(expression->left);
        Type right = program_expression_type(expression->right);
        if (left == FLOAT || right == FLOAT) return FLOAT;
        return left != INVALID ? left : right;
    }
    if (expression->kind == NEGATE || expression->kind == TRANSFER || expression->kind == AWAIT)
        return program_expression_type(expression->left);
    if (expression->kind == LOGICAL_NOT || expression->kind == TYPE_TEST) return BOOL;
    if (expression->kind == LITERAL && expression->token.text) {
        if (equal(expression->token.text, "true") || equal(expression->token.text, "false")) return BOOL;
        if (expression->token.kind == STRING) return TEXT;
        if (expression->token.kind == CHARACTER) return CHAR4;
        if (expression->token.kind == NUMBER)
            return strchr(expression->token.text, '.') ? FLOAT : INTEGER;
    }
    return INVALID;
}

static const char *program_temporary(Expression *expression, Type type) {
    if (type == VOID || type == INVALID) return "none";
    if (expression->kind == VARIABLE || expression->kind == LITERAL) return "read";
    if (expression->kind == TRANSFER) return "move";
    if (expression->kind == CAST) return "converted";
    if (expression->kind == FIELD || expression->kind == INDEX) return "place";
    if (expression->kind == CALL || expression->kind == METHOD || expression->kind == NEW_OBJECT ||
        expression->kind == AWAIT || expression->kind == SWITCH_EXPRESSION || expression->kind == LAMBDA)
        return "temporary";
    return "computed";
}

static void program_dump_expression(Expression *expression, unsigned depth, ProgramFunctions *lambdas) {
    if (!expression) return;
    Type type = program_expression_type(expression);
    program_indent(program_output, depth);
    fprintf(program_output, "[step=%u] expr kind=%s type=%s temporary=%s weak=%d readonly=%d",
            ++program_step, program_expression_kind(expression->kind), program_type(type),
            program_temporary(expression, type), expression->weak_access, expression->readonly_argument);
    program_origin(program_output, expression->token);
    if (expression->token.text && expression->kind != LITERAL)
        fprintf(program_output, " text=%s", expression->token.text);
    Function *target = sema_effects_expression_target(expression);
    if (!target) target = expression->specialization;
    if (target) fprintf(program_output, " target=%s", program_function_name(target));
    if (target && target->result_class && (type == OBJECT || type == WEAK || type == EMBEDDED))
        fprintf(program_output, " class=%s", target->result_class->name.text);
    if (expression->specialization)
        fprintf(program_output, " specialization=%s", program_function_name(expression->specialization));
    if (expression->callable_target)
        fprintf(program_output, " callable-target=%s", program_function_name(expression->callable_target));
    if (expression->lambda) fprintf(program_output, " lambda=%s", program_function_name(expression->lambda));
    if (expression->static_access)
        fprintf(program_output, " static-field=%s.%s", expression->static_access->declaring_class ?
                expression->static_access->declaring_class->name.text : "", expression->static_access->name);
    if (expression->conversion != NATIVE_NO_CONVERSION)
        fprintf(program_output, " conversion=%s", program_conversion(expression->conversion));
    if (expression->kind == CAST) fprintf(program_output, " conversion=cast nullable=%d", expression->cast_nullable);
    if (expression->indexed_write) fputs(" indexed-write=1", program_output);
    if (expression->iterator_check) fputs(" iterator-check=1", program_output);
    if (expression->resource_argument)
        fprintf(program_output, " borrow=%s", expression->resource_argument->name);
    if (expression->resource_parameter)
        fprintf(program_output, " native-parameter=%s", expression->resource_parameter->name);
    fputc('\n', program_output);
    switch (expression->kind) {
    case LAMBDA:
        program_add_function(lambdas, expression->lambda);
        break;
    case CALL:
        if (expression->left && expression->left->kind != VARIABLE)
            program_dump_expression(expression->left, depth + 1, lambdas);
        program_dump_arguments(expression->arguments, depth + 1, lambdas);
        break;
    case METHOD:
        program_dump_expression(expression->left, depth + 1, lambdas);
        program_dump_arguments(expression->arguments, depth + 1, lambdas);
        break;
    case INDEX:
        program_dump_expression(expression->left, depth + 1, lambdas);
        program_dump_expression(expression->right, depth + 1, lambdas);
        program_dump_arguments(expression->arguments, depth + 1, lambdas);
        break;
    case NEW_OBJECT:
        program_dump_arguments(expression->arguments, depth + 1, lambdas);
        break;
    case BINARY:
        program_dump_expression(expression->left, depth + 1, lambdas);
        program_dump_expression(expression->right, depth + 1, lambdas);
        break;
    case SWITCH_EXPRESSION:
        program_dump_expression(expression->left, depth + 1, lambdas);
        for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
            if (arm->pattern && arm->pattern->constant)
                program_dump_expression(arm->pattern->constant, depth + 1, lambdas);
            program_dump_expression(arm->result, depth + 1, lambdas);
        }
        break;
    case FIELD:
        program_dump_expression(expression->left, depth + 1, lambdas);
        break;
    case NEGATE: case LOGICAL_NOT: case CAST: case TYPE_TEST: case TRANSFER: case AWAIT:
        program_dump_expression(expression->left, depth + 1, lambdas);
        break;
    default:
        break;
    }
}

static void program_cleanup(FILE *output, Statement *statement, unsigned depth) {
    if (statement->kind == DECLARE || statement->kind == OWN || statement->kind == OBSERVE) {
        const char *kind = statement->kind == OWN ? "owned" :
                           statement->kind == OBSERVE ? "weak-alias" : "value";
        Type type = statement->type;
        int managed = type == OBJECT || type == WEAK || type == TEXT || type == NULL_TEXT ||
                      type == EMBEDDED || struct_for_type(type) != NULL;
        program_indent(output, depth);
        fprintf(output, "[step=%u] cleanup obligation=%s name=%s type=%s drop=%s "
                        "paths=normal,exception,suspension when=scope-exit final-access=%s\n",
                ++program_step, kind, statement->token.text ? statement->token.text : "-", program_type(type),
                managed ? "managed-or-native" : "none",
                statement->runtime_type == RT_NATIVE_RESOURCE ? "required-before-release" : "not-applicable");
    }
    if (statement->kind == TRY && statement->finally_body) {
        program_indent(output, depth);
        fprintf(output, "[step=%u] cleanup edge=finally paths=normal,exception suspension=resume-then-unwind\n",
                ++program_step);
    }
}

static void program_dump_block(Statement *, unsigned, ProgramFunctions *);

static void program_dump_statement(Statement *statement, unsigned depth, ProgramFunctions *lambdas) {
    for (; statement; statement = statement->next) {
        program_indent(program_output, depth);
        fprintf(program_output, "[step=%u] stmt kind=%s type=%s", ++program_step,
                program_statement_kind(statement->kind), program_type(statement->type));
        program_origin(program_output, statement->token);
        if (statement->token.text)
            fprintf(program_output, " text=%s", statement->token.text ? statement->token.text : "-");
        if (statement->atomic_block) fputs(" atomic=1", program_output);
        if (statement->unsafe_block) fputs(" unsafe=1", program_output);
        if (statement->assign_if_absent) fputs(" if-absent=1", program_output);
        if (statement->copy_constructor) fputs(" copy-construct=1", program_output);
        if (statement->local_class) fprintf(program_output, " local-class=%s", statement->local_class->name.text);
        if (statement->resource_class) fprintf(program_output, " owner-class=%s", statement->resource_class->name.text);
        if (statement->owner_exposed) fputs(" owner-exposed=1", program_output);
        if (statement->callback_exposed) fputs(" callback-exposed=1", program_output);
        fputc('\n', program_output);
        sema_effects_dump_calls(program_output, "", statement->effect_calls);
        program_cleanup(program_output, statement, depth);
        switch (statement->kind) {
        case DECLARE: case OWN: case OBSERVE: case SUPER:
            program_dump_expression(statement->value, depth + 1, lambdas);
            if (statement->kind != SUPER) {
                Type local_type = statement->type;
                Class *local_class = statement->resource_class;
                if (local_type == INVALID && local_class) local_type = OBJECT;
                if (local_type == INVALID && statement->runtime_type == RT_NATIVE_BUFFER) local_type = OBJECT;
                if (local_type == INVALID && statement->runtime_type == RT_NATIVE_RESOURCE) local_type = OBJECT;
                if (statement->copy_constructor && local_class) local_type = OBJECT;
                program_variables = program_bind(program_variables, statement->token.text, local_type, local_class);
            }
            break;
        case ASSIGN:
            program_dump_expression(statement->destination, depth + 1, lambdas);
            program_dump_expression(statement->value, depth + 1, lambdas);
            break;
        case RETURN: case INVOKE: case THROW:
            program_dump_expression(statement->value, depth + 1, lambdas);
            break;
        case IF:
            program_dump_expression(statement->value, depth + 1, lambdas);
            program_dump_block(statement->body, depth + 1, lambdas);
            program_dump_block(statement->alternative, depth + 1, lambdas);
            break;
        case WHILE:
            program_dump_expression(statement->value, depth + 1, lambdas);
            program_dump_block(statement->body, depth + 1, lambdas);
            break;
        case FOR_IN:
            program_dump_expression(statement->value, depth + 1, lambdas);
            program_dump_block(statement->body, depth + 1, lambdas);
            break;
        case BLOCK:
            program_dump_block(statement->body, depth + 1, lambdas);
            break;
        case SWITCH:
            program_dump_expression(statement->value, depth + 1, lambdas);
            for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
                if (arm->pattern && arm->pattern->constant)
                    program_dump_expression(arm->pattern->constant, depth + 1, lambdas);
                program_dump_block(arm->body, depth + 1, lambdas);
            }
            break;
        case TRY:
            program_dump_block(statement->body, depth + 1, lambdas);
            for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
                program_indent(program_output, depth + 1);
                fprintf(program_output, "[step=%u] catch", ++program_step);
                program_origin(program_output, clause->type_name);
                fputc('\n', program_output);
                program_dump_block(clause->body, depth + 2, lambdas);
            }
            program_dump_block(statement->finally_body, depth + 1, lambdas);
            break;
        default:
            break;
        }
    }
}

static void program_dump_block(Statement *body, unsigned depth, ProgramFunctions *lambdas) {
    program_dump_statement(body, depth, lambdas);
}

static int program_valid_statement(Statement *statement) {
    for (; statement; statement = statement->next) {
        if (statement->kind < DECLARE || statement->kind > RETHROW) return 0;
        if (statement->kind == TRY && !statement->finally_body && !statement->catches) return 0;
        if (!program_valid_statement(statement->body) ||
            !program_valid_statement(statement->alternative) ||
            !program_valid_statement(statement->finally_body)) return 0;
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            if (!clause->body || !program_valid_statement(clause->body)) return 0;
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            if (!program_valid_statement(arm->body)) return 0;
    }
    return 1;
}

static void program_dump_function(FILE *output, Function *function, ProgramFunctions *lambdas) {
    (void)output;
    int constructor = class_initializer(function) ||
                      (function->struct_owner && function->struct_owner->constructor == function);
    fprintf(program_output, "function name=%s type=%s owner=%s origin=%s:%d kind=%s\n",
            program_function_name(function), program_type(function->type),
            function->owner ? function->owner->name.text :
            function->struct_owner ? function->struct_owner->name.text : "-",
            function->name.path ? function->name.path : "<generated>", function->name.line,
            function->task_body ? "task" : function->isolate_body ? "isolate" :
            function->external ? "external" : constructor ? "constructor" : "ordinary");
    if (constructor) fputs("  constructor\n", program_output);
    if (function->scoped_borrow) fprintf(program_output, "  scoped-borrow=%s\n", function->scoped_borrow);
    sema_effects_dump(program_output, function);
    ProgramVariable *outer = program_variables;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        program_variables = program_bind(program_variables, parameter->name, parameter->type, parameter->class_type);
    program_dump_statement(function->body, 1, lambdas);
    program_variables = outer;
}

int sema_program_dump(FILE *output, const char *entry_path) {
    if (!output) return 0;
    program_output = output;
    program_entry_path = entry_path;
    ProgramFunctions functions = {0}, lambdas = {0};
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        program_add_function(&functions, structure->constructor);
        for (Function *method = structure->methods; method; method = method->next)
            program_add_function(&functions, method);
    }
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        for (Function *ctor = class_type->constructor; ctor; ctor = ctor->next_constructor)
            program_add_function(&functions, ctor);
        for (Function *method = class_type->methods; method; method = method->next)
            program_add_function(&functions, method);
    }
    for (Function *function = meo_context->functions; function; function = function->next)
        program_add_function(&functions, function);
    program_sort_functions(&functions);
    for (size_t i = 0; i < functions.count; ++i) {
        Function *function = functions.items[i];
        if (!function->external && !function->body)
            fail("resolved program inconsistency: function '%s' has no body", program_function_name(function));
        if (!program_valid_statement(function->body))
            fail("resolved program inconsistency: invalid control flow in '%s'",
                 program_function_name(function));
        if (!sema_effects_validate(function))
            fail("resolved program inconsistency: invalid effect facts in '%s'",
                 program_function_name(function));
    }
    program_step = 0;
    fputs("typed-program v1\n", output);
    fprintf(output, "roots functions=%zu\n", functions.count);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        if (!class_type->name.path || strcmp(class_type->name.path, entry_path)) continue;
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            fprintf(output, "static-field owner=%s name=%s type=%s lifetime=static-initializer\n",
                    class_type->name.text, field->name, program_type(field->type));
            program_dump_expression(field->initializer, 1, &lambdas);
        }
    }
    for (size_t i = 0; i < functions.count; ++i)
        program_dump_function(output, functions.items[i], &lambdas);
    for (size_t i = 0; i < lambdas.count; ++i)
        program_dump_function(output, lambdas.items[i], &lambdas);
    fputs("end typed-program\n", output);
    return !ferror(output);
}
