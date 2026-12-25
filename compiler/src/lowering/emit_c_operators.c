#include "../codegen/c/emit_c_operators.h"
#include "../codegen/c/emit_c_exceptions.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_strings.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"
#include <errno.h>
#include <stdlib.h>

static int is_int64_min_magnitude(const char *text) {
    while (*text == '0')
        ++text;
    return equal(text, "9223372036854775808");
}

Value emit_c_lower_operator(EmitCContext *ctx, Expression *e, Type expected) {
    const char *text = e->token.text;
    Value left, right;
    if (equal(text, "~") || equal(text, "|") || equal(text, "&") || equal(text, "^")) {
        Type type = hint(e->left);
        StructType *flags = struct_for_type(type);
        if (!flags || !flags->flags_type)
            fail("operator '%s' requires flags operands", text);
        left = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, type));
        if (equal(text, "~"))
            return (Value){emit_c_format("((%s)((~(uint64_t)%s) & %s))",
                                  emit_c_type(type), left.code,
                                  emit_c_enum_integer_literal(flags, flags->flags_mask)), type};
        right = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->right, type));
        return (Value){emit_c_format("((%s)(%s %s %s))", emit_c_type(type), left.code,
                              text, right.code), type};
    }
    if (equal(text, "??")) {
        left = emit_c_lowering_lower(ctx, e->left, expected);
        if (!left.present)
            fail("'?" "?' requires a nullable value on the left");
        if (e->coalesce_throw_line) {
            /* Only the present path continues. Keep effects of the left
               operand, but not those of the terminating exception path. */
            int live = meo_context->current_this_live;
            fprintf(ctx->output, "    if (!(%s)) {\n    meo_source_line = %d;\n",
                    left.present, e->coalesce_throw_line);
            emit_c_throw(ctx, e->right, e->token.path, e->coalesce_throw_line);
            meo_context->current_this_live = live;
            fputs("    }\n", ctx->output);
            /* The original temporary and its cleanup remain in the enclosing scope. */
            left.present = NULL;
            return left;
        }
        Value result;
        if (emit_c_managed_struct(left.type))
            result = emit_c_lowering_owned_result(ctx, emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(left, left.type, 1), left.type}), NULL);
        else
            result = left.type == TEXT ? emit_c_lowering_text_temporary(ctx, emit_c_lowering_take_text(left), NULL) :
                     emit_c_lowering_temporary(ctx, (Value){left.code, left.type});
        Value present = emit_c_lowering_temporary(ctx, (Value){left.present, BOOL});
        fprintf(ctx->output, "    if (!%s) {\n", present.code);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Type optional = nullable_type(left.type);
        right = emit_c_lowering_expect(ctx, e->right, optional ? optional : left.type);
        if (left.type == TEXT)
            fprintf(ctx->output, "    meo_string_replace(&%s, %s);\n", result.code, emit_c_lowering_take_text(right));
        else if (emit_c_managed_struct(left.type)) {
            Value staged = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(right, left.type, 1), left.type});
            emit_c_drop_storage(ctx->output, result.code, left.type);
            fprintf(ctx->output, "    %s = %s;\n", result.code, staged.code);
        } else
            fprintf(ctx->output, "    %s = %s;\n", result.code, right.code);
        if (emit_c_lowering_nullable(right)) {
            fprintf(ctx->output, "    %s = %s;\n", present.code, right.present);
            result.present = present.code;
            result.known_present = left.known_present;
        }
        emit_c_lowering_cleanup_to(ctx, boundary);
        fputs("    }\n", ctx->output);
        return result;
    }
    if (short_circuit(e)) {
        Value result = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, e->left, BOOL));
        fprintf(ctx->output, "    if (%s%s) {\n", *text == '|' ? "!" : "", result.code);
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        FlowState saved = flow_begin_rhs(e);
        right = emit_c_lowering_expect(ctx, e->right, BOOL);
        flow_restore(saved);
        fprintf(ctx->output, "    %s = %s;\n", result.code, right.code);
        emit_c_lowering_cleanup_to(ctx, boundary);
        fputs("    }\n", ctx->output);
        return result;
    }
    if (comparison(text)) {
        if ((equal(text, "==") || equal(text, "!=")) &&
            (emit_c_is_null(e->left) || emit_c_is_null(e->right))) {
            Value value = emit_c_lowering_lower(ctx, emit_c_is_null(e->left) ? e->right : e->left, INVALID);
            const char *present = value.present;
            if (value.type == WEAK || value.type == EMBEDDED)
                present = emit_c_format("(%s != NULL)", emit_c_lowering_target_code(value));
            if (e->iterator_check)
                present = emit_c_format("(%s && %s.source_state != MEO_SOURCE_INVALID)", present,
                                        emit_c_name("meo_iteration_", e->left->token.text));
            if (is_native_pointer(value.type))
                present = emit_c_format("(%s != NULL)", value.code);
            if (!present)
                fail("null comparison requires a nullable value");
            return (Value){emit_c_format("%s%s", *text == '=' ? "!" : "", present), BOOL};
        }
        Type operand = hint(e->left);
        if (!operand)
            operand = hint(e->right);
        if (!operand && has_fractional_literal(e))
            operand = FLOAT;
        left = emit_c_lowering_lower(ctx, e->left, operand);
        Type optional = nullable_type(left.type);
        StructType *structure = struct_for_type(left.type);
        if ((optional || structure) && (equal(text, "==") || equal(text, "!="))) {
            left = emit_c_lowering_temporary(ctx, left);
            if (structure) {
                right = emit_c_lowering_lower(ctx, e->right, left.type);
                if (right.type != left.type)
                    fail("struct equality requires matching types '%s' and '%s'",
                         type_name(left.type), type_name(right.type));
            } else {
                right = emit_c_lowering_expect(ctx, e->right, optional);
            }
            right = emit_c_lowering_temporary(ctx, right);
            return (Value){emit_c_format("%s%s", *text == '!' ? "!" : "", emit_c_value_equality(left, right)), BOOL};
        }
        if (emit_c_lowering_nullable(left) || left.type == VOID || left.type == WEAK || left.type == EMBEDDED ||
            left.type == TEXT || structure ||
            (is_native_pointer(left.type) && !equal(text, "==") && !equal(text, "!=")) ||
            ((left.type == BOOL || left.type == CHAR4) &&
             (*text == '<' || *text == '>')))
            fail("operator '%s' cannot compare %s", text, type_name(left.type));
        left = emit_c_lowering_temporary(ctx, left);
        right = emit_c_lowering_expect(ctx, e->right, left.type);
        if (equal(text, "==") || equal(text, "!="))
            return (Value){emit_c_format("%s%s", *text == '!' ? "!" : "", emit_c_value_equality(left, right)), BOOL};
        return (Value){emit_c_format("(%s %s %s)", left.code, text, right.code), BOOL};
    }
    if (equal(text, "+") && (hint(e->left) == TEXT || hint(e->right) == TEXT)) {
        left = emit_c_string_operand(ctx, e->left);
        right = emit_c_string_operand(ctx, e->right);
        Value result = emit_c_lowering_text_temporary(ctx, "(MeoString){0}", NULL);
        fprintf(ctx->output, "    meo_string_append(&%s, %s);\n", result.code, left.code);
        fprintf(ctx->output, "    meo_string_append(&%s, %s);\n", result.code, right.code);
        return result;
    }
    Type inferred = hint(e);
    if (inferred)
        expected = inferred;
    else if (!expected && has_fractional_literal(e))
        expected = FLOAT;
    if (e->kind == NEGATE && expected != FLOAT && expected != FLOAT32 &&
        e->left->kind == LITERAL && e->left->token.kind == NUMBER &&
        !has_fractional_literal(e->left)) {
        Type type = is_integer_type(expected) ? expected : INTEGER;
        if (type == INTEGER && is_int64_min_magnitude(e->left->token.text))
            return (Value){"INT64_MIN", INTEGER};
        if (type == TYPE_UINT64) {
            errno = 0;
            unsigned long long magnitude = strtoull(e->left->token.text, NULL, 10);
            if (errno == ERANGE || magnitude)
                fail("uint64 literal is out of range");
            return (Value){"UINT64_C(0)", type};
        }
        if (type != INTEGER) {
            errno = 0;
            unsigned long long magnitude = strtoull(e->left->token.text, NULL, 10);
            int64_t minimum = emit_c_integer_min(type);
            if (errno == ERANGE || magnitude > (uint64_t)(-minimum))
                fail("%s literal is out of range", type_name(type));
            return (Value){emit_c_format("(-INT64_C(%llu))", magnitude), type};
        }
    }
    left = emit_c_lowering_lower(ctx, e->left, expected);
    if (emit_c_lowering_nullable(left) || !is_numeric_type(left.type))
        fail("arithmetic requires numeric operands");
    if (e->kind == NEGATE) {
        const char *code = emit_c_format(is_integer_type(left.type) ? "meo_sub(0, %s)" : "(-%s)", left.code);
        if (left.type == TYPE_UINT64)
            code = emit_c_format("meo_u64_sub(0, %s)", left.code);
        else if (is_integer_type(left.type) && left.type != INTEGER)
            code = emit_c_format("meo_integer_checked(%s, INT64_C(%lld), INT64_C(%lld))",
                                 code, (long long)emit_c_integer_min(left.type), (long long)emit_c_integer_max(left.type));
        return (Value){code, left.type};
    }
    left = emit_c_lowering_temporary(ctx, left);
    right = emit_c_lowering_expect(ctx, e->right, left.type);
    if (is_integer_type(left.type)) {
        const char *helper = *text == '+' ? "add" : *text == '-' ? "sub" :
                             *text == '*' ? "mul" : *text == '/' ? "div" : "mod";
        const char *code = emit_c_format(left.type == TYPE_UINT64 ? "meo_u64_%s(%s, %s)" : "meo_%s(%s, %s)", helper, left.code, right.code);
        if (left.type != INTEGER && left.type != TYPE_UINT64)
            code = emit_c_format("meo_integer_checked(%s, INT64_C(%lld), INT64_C(%lld))",
                                 code, (long long)emit_c_integer_min(left.type), (long long)emit_c_integer_max(left.type));
        return (Value){code, left.type};
    }
    if (*text == '%')
        fail("modulo requires integer operands");
    return (Value){emit_c_format("(%s %c %s)", left.code, *text, right.code), left.type};
}
