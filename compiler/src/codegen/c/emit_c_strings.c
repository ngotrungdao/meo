#include "emit_c_strings.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <string.h>

Value emit_c_string_operand(EmitCContext *ctx, Expression *e) {
    /* A call cannot change a plain local value binding. Borrow its bytes for the operation. */
    if (e->kind == VARIABLE) {
        Binding *local = find_local(e->token.text);
        if (local && local->type == TEXT)
            return (Value){emit_c_name("vo_v_", local->name), TEXT};
    }
    return emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e, TEXT));
}

void emit_c_conversion_failure(EmitCContext *ctx, Expression *e, const char *present) {
    Token name = {NAME, "ConversionError", 0, NULL, NULL, NULL, NULL};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ConversionError type");
    fprintf(ctx->output, "    if (!%s) %s((%s){0}, %s, %d);\n", present,
            emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            emit_c_quoted_source_path(e->token.path), e->token.line);
}

Value emit_c_lower_string_method(EmitCContext *ctx, Expression *e) {
    const StringOperation *operation = string_operation(e->token);
    if (e->weak_access)
        fail("string methods use '.' on a non-null string");
    unsigned count = 0;
    for (Expression *argument = e->arguments; argument; argument = argument->next) {
        if (argument->argument_label)
            fail("string methods use positional arguments");
        ++count;
    }
    unsigned arity = 0;
    while (arity < sizeof operation->parameters / sizeof operation->parameters[0] &&
           operation->parameters[arity])
        ++arity;
    if (count != arity)
        fail("string method '%s' expects %u argument(s)", operation->name, arity);

    const char *arguments = emit_c_string_operand(ctx, e->left).code;
    unsigned index = 0;
    for (Expression *argument = e->arguments; argument; argument = argument->next) {
        Type type = operation->parameters[index++];
        Value value = type == TEXT ? emit_c_string_operand(ctx, argument) : emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, argument, type));
        arguments = emit_c_format("%s, %s", arguments, value.code);
    }
    if (operation->result == TEXT) {
        Value result = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
        fprintf(ctx->output, "    %s(&%s, %s);\n", operation->runtime, result.code, arguments);
        return result;
    }
    if (((is_integer_type(base_value_type(operation->result)) ||
          base_value_type(operation->result) == CHAR4) &&
         (equal(operation->runtime, "vo_string_try_parse_int64") ||
          equal(operation->runtime, "vo_string_try_parse_uint64") ||
          equal(operation->runtime, "vo_string_try_parse_char4"))) ||
        equal(operation->name, "tryParseFloat32") || equal(operation->name, "parseFloat32") ||
        equal(operation->name, "tryParseFloat64") || equal(operation->name, "parseFloat64") ||
        equal(operation->name, "tryParseBool") || equal(operation->name, "parseBool")) {
        const char *present = emit_c_format("vo_parse_present_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        Type type = base_value_type(operation->result);
        Type initial = type == TYPE_UINT64 ? TYPE_UINT64 : is_integer_type(type) ? INTEGER : type;
        Value result = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s, &%s)", operation->runtime, arguments, present), initial});
        if (initial != type)
            result = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_integer_try_range(%s, INT64_C(%lld), INT64_C(%lld), &%s)",
                result.code, (long long)emit_c_integer_min(type), (long long)emit_c_integer_max(type), present), type});
        if (operation->result != type)
            result.present = present;
        else
            emit_c_conversion_failure(ctx, e, present);
        return result;
    }
    return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", operation->runtime, arguments), operation->result});
}

typedef struct PrintPart {
    const char *start, *end;
    Value value;
    struct PrintPart *next;
} PrintPart;

static PrintPart **append_text(PrintPart **tail, const char *start, const char *end) {
    if (start == end)
        return tail;
    *tail = allocate(sizeof(**tail));
    (*tail)->start = start;
    (*tail)->end = end;
    return &(*tail)->next;
}

static PrintPart **prepare_print(EmitCContext *ctx, PrintPart **tail, Expression *e, int depth) {
    const char *text = e->token.text;
    if (depth > 256)
        fail("interpolation nesting limit exceeded");
    if (e->kind == LITERAL && e->token.kind == STRING) {
        return append_text(tail, text + 1, text + strlen(text) - 1);
    } else if (e->kind == LITERAL && e->token.kind == TEMPLATE) {
        const char *cursor = text + 1, *start = cursor;
        const char *end = text + strlen(text) - 1;
        Expression *embedded = e->arguments;
        while (cursor < end) {
            if (*cursor == '\\' && cursor + 1 < end) {
                cursor += 2;
            } else if (cursor[0] == '$' && cursor[1] == '{') {
                tail = append_text(tail, start, cursor);
                tail = prepare_print(ctx, tail, embedded, depth + 1);
                start = cursor = embedded->interpolation_end;
                embedded = embedded->next;
            } else {
                cursor++;
            }
        }
        return append_text(tail, start, end);
    } else {
        Value value = emit_c_lowering_lower(ctx, e, INVALID);
        if (value.type == VOID || value.type == EMBEDDED || (value.type == WEAK && !emit_c_is_null(e)))
            fail("cannot print %s", type_name(value.type));
        if (emit_c_is_null(e)) {
            static const char null_text[] = "null";
            return append_text(tail, null_text, null_text + 4);
        }
        *tail = allocate(sizeof(**tail));
        (*tail)->value = value.type == TEXT ? value : emit_c_lowering_temporary(ctx, value);
        return &(*tail)->next;
    }
}

Value emit_c_lower_template(EmitCContext *ctx, Expression *e) {
    PrintPart *parts = NULL;
    Value result = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
    prepare_print(ctx, &parts, e, 0);
    for (PrintPart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            fprintf(ctx->output, "    vo_string_append(&%s, vo_string_literal(%s));\n",
                    result.code, emit_c_quoted_text(part->start, part->end));
            continue;
        }
        if (value.present)
            fprintf(ctx->output, "    if (!%s) vo_string_append(&%s, vo_string_literal(\"null\")); else {\n",
                    value.present, result.code);
        switch (value.type) {
        case TEXT: fprintf(ctx->output, "    vo_string_append(&%s, %s);\n", result.code, value.code); break;
        case CHAR4: fprintf(ctx->output, "    vo_string_append_char4(&%s, %s);\n", result.code, value.code); break;
        case INTEGER: case TYPE_INT8: case TYPE_INT16: case TYPE_INT32: case TYPE_UINT8: case TYPE_UINT16: case TYPE_UINT32:
            fprintf(ctx->output, "    vo_string_append_int(&%s, %s);\n", result.code, value.code); break;
        case TYPE_UINT64: fprintf(ctx->output, "    vo_string_append_uint(&%s, %s);\n", result.code, value.code); break;
        case FLOAT: case FLOAT32:
            fprintf(ctx->output, "    vo_string_append_float(&%s, %s, %d);\n", result.code, value.code,
                    value.type == FLOAT32 ? 9 : 17);
            break;
        case BOOL: fprintf(ctx->output, "    vo_string_append(&%s, vo_string_literal((%s) ? \"true\" : \"false\"));\n",
                           result.code, value.code); break;
        default: fail("cannot interpolate %s", type_name(value.type));
        }
        if (value.present)
            fputs("    }\n", ctx->output);
    }
    return result;
}

void emit_c_lowering_print_expression(EmitCContext *ctx, Expression *e) {
    PrintPart *parts = NULL;
    prepare_print(ctx, &parts, e, 0);
    for (PrintPart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            fprintf(ctx->output, "    vo_write(%s);\n", emit_c_quoted_text(part->start, part->end));
            continue;
        }
        if (value.present)
            fprintf(ctx->output, "    if (!%s) vo_write(\"null\"); else {\n", value.present);
        switch (value.type) {
        case TEXT: fprintf(ctx->output, "    vo_write_text(%s);\n", value.code); break;
        case CHAR4: fprintf(ctx->output, "    vo_print_char4(%s);\n", value.code); break;
        case INTEGER: case TYPE_INT8: case TYPE_INT16: case TYPE_INT32: case TYPE_UINT8: case TYPE_UINT16: case TYPE_UINT32:
            fprintf(ctx->output, "    vo_print_int(%s);\n", value.code); break;
        case TYPE_UINT64: fprintf(ctx->output, "    vo_print_uint(%s);\n", value.code); break;
        case FLOAT: fprintf(ctx->output, "    vo_print_float(%s);\n", value.code); break;
        case FLOAT32: fprintf(ctx->output, "    vo_print_float32(%s);\n", value.code); break;
        case BOOL: fprintf(ctx->output, "    vo_write((%s) ? \"true\" : \"false\");\n", value.code); break;
        default: fail("cannot print %s", type_name(value.type));
        }
        if (value.present)
            fputs("    }\n", ctx->output);
    }
}

