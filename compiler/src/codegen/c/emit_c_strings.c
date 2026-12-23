#include "emit_c_strings.h"
#include "emit_c_callable.h"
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

Value emit_c_conversion_result(EmitCContext *ctx, Expression *e, Type target, Value result, const char *present) {
    if (has_nullable_storage(target)) {
        result.present = present;
        return result;
    }
    Token name = {NAME, "ConversionError", 0, NULL, NULL, NULL, NULL};
    StructType *error = find_struct(name);
    if (!error || !error->exception_type)
        fail("missing built-in ConversionError type");
    fprintf(ctx->output, "    if (!%s) %s((%s){0}, %s, %d);\n", present,
            emit_c_symbol("vo_throw_", error->name), emit_c_type(error->type),
            emit_c_quoted_source_path(e->token.path), e->token.line);
    return result;
}

const char *emit_c_text_helper(EmitCContext *ctx, const char *symbol) {
    emit_c_use_helper(ctx, &ctx->text_uses, symbol);
    ctx->features |= USE_TEXT;
    return symbol;
}

Value emit_c_lower_string_method(EmitCContext *ctx, Expression *e) {
    const ResolvedStringCall *resolved = resolve_string_call(e);
    if (resolved->declaration && !resolved->runtime) {
        Function *target = resolved->declaration;
        Expression first = *e->left;
        first.next = e->arguments;
        first.argument_label = NULL;
        const char *arguments = emit_c_lowering_arguments(ctx, e, &first, target, "");
        emit_c_reference(ctx, target);
        return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)",
            emit_c_function_name(target), arguments), target->type});
    }
    int text = resolved->provider != STRING_CORE;
    if (text) emit_c_text_helper(ctx, resolved->runtime);
    if (resolved->provider == STRING_CASE || resolved->provider == STRING_CASE_WORKSPACE) ctx->features |= USE_CASE;

    const char *arguments = emit_c_string_operand(ctx, e->left).code;
    if (text) arguments = emit_c_format("vo_text_span(%s)", arguments);
    unsigned index = 0;
    for (Expression *argument = e->arguments; argument; argument = argument->next) {
        Type type = resolved->parameters[index++];
        Value value = type == TEXT ? emit_c_string_operand(ctx, argument) : emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, argument, type));
        arguments = emit_c_format(text && type == TEXT ? "%s, vo_text_span(%s)" : "%s, %s", arguments, value.code);
    }
    if (resolved->provider == STRING_CASE_WORKSPACE) {
        Value scratch = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
        arguments = emit_c_format("%s, &%s", arguments, scratch.code);
    }
    if (resolved->result == TEXT) {
        Value result = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
        if (resolved->result_sink) {
            const char *sink = emit_c_format("vo_text_result_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoTextResult %s = {&%s};\n", sink, result.code);
            fprintf(ctx->output, "    %s(&%s, %s);\n", resolved->runtime, sink, arguments);
        } else {
            fprintf(ctx->output, "    %s(&%s, %s);\n", resolved->runtime, result.code, arguments);
        }
        return result;
    }
    if (resolved->parses) {
        const char *present = emit_c_format("vo_parse_present_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        Type type = base_value_type(resolved->result);
        Type initial = type == TYPE_UINT64 ? TYPE_UINT64 : is_integer_type(type) ? INTEGER : type;
        Value result = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s, &%s)", resolved->runtime, arguments, present), initial});
        if (initial != type)
            result = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_integer_try_range(%s, INT64_C(%lld), INT64_C(%lld), &%s)",
                result.code, (long long)emit_c_integer_min(type), (long long)emit_c_integer_max(type), present), type});
        return emit_c_conversion_result(ctx, e, resolved->result, result, present);
    }
    return emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", resolved->runtime, arguments), resolved->result});
}

typedef struct TemplatePart {
    const char *start, *end;
    Value value;
    struct TemplatePart *next;
} TemplatePart;

static TemplatePart **append_text(TemplatePart **tail, const char *start, const char *end) {
    if (start == end)
        return tail;
    *tail = allocate(sizeof(**tail));
    (*tail)->start = start;
    (*tail)->end = end;
    return &(*tail)->next;
}

static TemplatePart **prepare_template(EmitCContext *ctx, TemplatePart **tail, Expression *e, int depth) {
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
                tail = prepare_template(ctx, tail, embedded, depth + 1);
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

void emit_c_append_value(EmitCContext *ctx, Value result, Value value) {
    switch (value.type) {
    case TEXT: fprintf(ctx->output, "    vo_string_append(&%s, %s);\n", result.code, value.code); break;
    case CHAR4: fprintf(ctx->output, "    vo_string_append_char4(&%s, %s);\n", result.code, value.code); break;
    case INTEGER: case TYPE_INT8: case TYPE_INT16: case TYPE_INT32: case TYPE_UINT8: case TYPE_UINT16: case TYPE_UINT32:
    case TYPE_UINT64:
        fprintf(ctx->output, "    %s(&%s, %s);\n",
                emit_c_text_helper(ctx, value.type == TYPE_UINT64 ? "vo_text_append_uint" : "vo_text_append_int"),
                result.code, value.code);
        break;
    case FLOAT: case FLOAT32:
        fprintf(ctx->output, "    %s(&%s, %s, %d);\n", emit_c_text_helper(ctx, "vo_text_append_float"), result.code, value.code,
                value.type == FLOAT32);
        break;
    case BOOL: fprintf(ctx->output, "    vo_string_append(&%s, vo_string_literal((%s) ? \"true\" : \"false\"));\n",
                       result.code, value.code); break;
    default: fail("cannot interpolate %s", type_name(value.type));
    }
}

Value emit_c_lower_template(EmitCContext *ctx, Expression *e) {
    TemplatePart *parts = NULL;
    Value result = emit_c_lowering_text_temporary(ctx, "(VoString){0}", NULL);
    prepare_template(ctx, &parts, e, 0);
    for (TemplatePart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            fprintf(ctx->output, "    vo_string_append(&%s, vo_string_literal(%s));\n",
                    result.code, emit_c_quoted_text(part->start, part->end));
            continue;
        }
        if (value.present)
            fprintf(ctx->output, "    if (!%s) vo_string_append(&%s, vo_string_literal(\"null\")); else {\n",
                    value.present, result.code);
        emit_c_append_value(ctx, result, value);
        if (value.present)
            fputs("    }\n", ctx->output);
    }
    return result;
}
