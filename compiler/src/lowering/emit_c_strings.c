#include "../codegen/c/emit_c_strings.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_dispatch.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
#include <string.h>

Value emit_c_string_operand(EmitCContext *ctx, Expression *e) {
    /* A call cannot change a plain local value binding. Borrow its bytes for the operation. */
    if (e->kind == VARIABLE) {
        Binding *local = find_local(e->token.text);
        if (local && local->type == TEXT)
            return (Value){emit_c_name("meo_v_", local->name), TEXT};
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
            emit_c_symbol("meo_throw_", error->name), emit_c_type(error->type),
            emit_c_quoted_source_path(e->token.path), e->token.line);
    return result;
}

Value emit_c_lower_string_method(EmitCContext *ctx, Expression *e) {
    Function *target = resolve_default_call(e, TEXT)->declaration;
    if (!target) {
        Value receiver = emit_c_string_operand(ctx, e->left);
        return emit_c_lowering_temporary(ctx, (Value){
            emit_c_format("meo_string_byte_length(%s)", receiver.code), INTEGER});
    }
    /* The synthetic receiver must preserve the source range of the original operand. */
    Expression *first = allocate(sizeof(*first));
    *first = *e->left;
    first->next = e->arguments;
    first->argument_label = NULL;
    const char *boundary = target->type == TEXT ? emit_c_lowering_cleanup_mark(ctx) : NULL;
    const char *arguments = emit_c_lowering_arguments(ctx, e, first, target, "");
    emit_c_reference(ctx, target);
    const char *name = emit_c_function_name(target);
    const char *call = emit_c_has_call_site(target)
        ? emit_c_format("%s_at(%s, %s, %d)", name, arguments,
                        emit_c_quoted_source_path(e->token.path), e->token.line)
        : emit_c_format("%s(%s)", name, arguments);
    Value result = emit_c_lowering_temporary(ctx, (Value){call, target->type});
    if (!boundary) return emit_c_unpack_storage(result, NULL);
    emit_c_lowering_cleanup_to(ctx, boundary);
    return emit_c_lowering_owned_result(ctx, result, NULL);
}

typedef struct TemplatePart {
    const char *start, *end;
    Value value;
    int null_literal;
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
        *tail = allocate(sizeof(**tail));
        (*tail)->null_literal = emit_c_is_null(e);
        if (!(*tail)->null_literal)
            (*tail)->value = value.type == TEXT ? value : emit_c_lowering_temporary(ctx, value);
        return &(*tail)->next;
    }
}

static void emit_sink_call(EmitCContext *ctx, Value output, Function *target, const char *argument) {
    target->external_called = 1;
    emit_c_reference(ctx, target);
    fprintf(ctx->output, "    MEO_SINK_CALL(&%s, %s(&meo_sink%s%s));\n",
            output.code, emit_c_function_name(target), argument ? ", " : "", argument ? argument : "");
}

static void template_operation(EmitCContext *ctx, Value result, Token site,
                               const char *role, const char *input) {
    site.text = role;
    Function *target = compiler_default_binding(VOID, site);
    if (!target) fail("missing template operation '%s'", role);
    if (!input) {
        emit_sink_call(ctx, result, target, NULL);
        return;
    }
    target->external_called = 1;
    emit_c_reference(ctx, target);
    fprintf(ctx->output, "    MEO_INPUT_CALL(&%s, %s, %s(&meo_sink, meo_string_span(meo_call.input)));\n",
            result.code, input, emit_c_function_name(target));
}

void emit_c_append_value(EmitCContext *ctx, Value result, Value value, Function *target) {
    if (!is_primitive_scalar(value.type)) fail("cannot interpolate %s", type_name(value.type));
    if (!target) fail("missing scalar formatter for %s", type_name(value.type));
    emit_sink_call(ctx, result, target, value.code);
}

Value emit_c_lower_template(EmitCContext *ctx, Expression *e) {
    TemplatePart *parts = NULL;
    Value result = emit_c_lowering_text_temporary(ctx, "(MeoString){0}", NULL);
    /* Evaluate first. A substitution may throw or suspend before any sink is open. */
    prepare_template(ctx, &parts, e, 0);
    template_operation(ctx, result, e->token, "start", NULL);
    for (TemplatePart *part = parts; part; part = part->next) {
        Value value = part->value;
        if (part->start) {
            const char *literal = emit_c_quoted_text(part->start, part->end);
            template_operation(ctx, result, e->token, "literal", emit_c_format("meo_string_literal(%s)", literal));
            continue;
        }
        if (part->null_literal || value.present) {
            if (value.present) fprintf(ctx->output, "    if (!%s) {\n", value.present);
            template_operation(ctx, result, e->token, "null", NULL);
            if (part->null_literal) continue;
            fputs("    } else {\n", ctx->output);
        }
        if (value.type == TEXT) {
            template_operation(ctx, result, e->token, "text", value.code);
        } else {
            Token method = e->token;
            method.text = "toString";
            Function *target = is_primitive_scalar(value.type) ? compiler_default_binding(value.type, method) : NULL;
            emit_c_append_value(ctx, result, value, target);
        }
        if (value.present) fputs("    }\n", ctx->output);
    }
    template_operation(ctx, result, e->token, "finish", NULL);
    return result;
}
