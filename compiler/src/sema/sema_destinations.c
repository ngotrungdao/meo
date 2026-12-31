#include "sema_discovery.h"

/* Check the signed expression as one literal so the minimum signed
   value remains representable. Use the destination precision. */
void check_number(Expression *e, Type type) {
    int negative = e->kind == NEGATE && equal(e->token.text, "-");
    Expression *number = negative ? e->left : e;
    if (!number || number->kind != LITERAL || number->token.kind != NUMBER) return;
    const char *text = number->token.text;
    locate(e->token);
    if (is_float_type(type)) {
        double value;
        if (!float_literal_fits(text, type, &value))
            fail("%s literal is out of range", type_name(type));
    } else if (is_integer_type(type) && !has_fractional_literal(number)) {
        uint64_t magnitude;
        if (!integer_literal_fits(text, type, negative, &magnitude))
            fail("%s literal is out of range", type_name(type));
    }
}

void check_weak_input(Expression *e, Class *owner) {
    if (!owner || !e || is_null_literal(e)) return;
    locate(e->token);
    checked_reference_source(e, owner, 0);
}

Binding *checked_type_operand(Expression *e) {
    if (is_null_literal(e->left)) return NULL;
    Binding *binding = object_binding(e->left);
    if (binding->list_type || !binding->class_type)
        fail("%s source must be a class or interface reference", e->kind == CAST ? "cast" : "type test");
    return binding;
}

void require_exception_value(Expression *e, Token token) {
    StructType *exception = struct_for_type(expression_value_type(e));
    if (!exception || !exception->exception_type) {
        locate(token);
        fail("throw requires an exception value");
    }
}

void check_discarded_task(Expression *e) {
    if (e->kind == LAMBDA && e->lambda->task_body)
        fail(e->lambda->isolate_body ? "isolate requires a strong or embedded Isolate<T> owner" :
             "async requires a strong or embedded Task<T> owner");
}

/* Check only resolved value positions. Contextual literals take their
   width from the destination. Ownership and adapters have separate rules. */
void discover_destination(Expression *e, Type expected, Class *weak, const char *role) {
    discover(e, expected, weak);
    if (e && expected) check_number(e, base_value_type(expected));
    if (!e || !expected || expected == VOID || expected == OBJECT ||
        expected == WEAK || expected == EMBEDDED || weak) return;
    if (is_null_literal(e)) {
        if (!has_nullable_storage(expected) && !is_native_pointer(expected)) {
            locate(e->token);
            if (role) fail("%s: cannot assign null to %s", role, type_name(expected));
            fail("cannot assign null to %s", type_name(expected));
        }
        return;
    }
    /* A nullable result may reach the destination through indexing, a
       coalescing expression or await, independently of the outer syntax. */
    if (!role && (e->kind == INDEX || e->kind == AWAIT ||
        (e->kind == BINARY && equal(e->token.text, "??")))) {
        Type result = expression_value_type(e);
        if (has_nullable_storage(result) && !has_nullable_storage(expected)) {
            locate(e->token);
            require_value_type(expected, base_value_type(result), 1);
        }
        return;
    }
    if (!meo_context->report && !role) return;
    if (e->kind == VARIABLE && !find_local(e->token.text)) {
        StructType *signature = struct_for_type(base_value_type(expected));
        if (signature && signature->callable_type) return;
        require_variable(NULL, e->token.text);
    }
    if (!role && e->kind != VARIABLE && e->kind != FIELD && e->kind != LITERAL && e->kind != CALL &&
        e->kind != METHOD) return;
    if (e->kind == FIELD && e->callable_target) return;
    Type base = base_value_type(expected);
    if (role && e->kind == SWITCH_EXPRESSION) return; /* each arm has its own destination */
    if (role && e->kind == NEW_OBJECT) {
        locate(e->token);
        fail("%s: expected %s, got a constructor", role, type_name(expected));
    }
    Type actual = expression_value_type(e);
    if (role) {
        locate(e->token);
        Type numeric = numeric_default(e);
        if (numeric && (is_float_type(base) || (is_integer_type(base) && numeric == INTEGER)))
            actual = base;
        if (actual) require_destination_type(expected, base_value_type(actual), has_nullable_storage(actual), role);
        return;
    }
    if (e->kind == LITERAL && e->token.kind == NUMBER &&
        (is_float_type(base) || (is_integer_type(base) && !has_fractional_literal(e))))
        actual = base;
    if (actual == WEAK && has_nullable_storage(expected)) {
        locate(e->token);
        require_value_type(expected, actual, 0);
    }
    if (actual && actual != WEAK && actual != OBJECT)
        require_value_type(expected, base_value_type(actual), has_nullable_storage(actual));
}

void discover_value(Expression *e, Type expected, Class *weak) {
    discover_destination(e, expected, weak, NULL);
}

static void check_coalesce(Expression *e) {
    Type storage = expression_storage_type(e->left);
    if (!optional_slot(e->left, storage)) {
        locate(e->token);
        fail("'?" "?' requires a nullable value on the left");
    }
}

void check_operand(Expression *input, Type expected) {
    if (is_null_literal(input)) {
        locate(input->token);
        fail("cannot assign null to %s", type_name(expected));
    }
    Type actual = expression_value_type(input);
    if (expected == BOOL && actual && actual != BOOL && !has_nullable_storage(actual)) {
        locate(input->token);
        require_value_type(BOOL, actual, 0);
    }
    if (has_nullable_storage(actual)) {
        locate(input->token);
        require_value_type(expected ? expected : base_value_type(actual), base_value_type(actual), 1);
    }
}

void discover_binary(Expression *e, Type expected) {
    if (e->coalesce_throw_line) {
        discover(e->left, nullable_type(base_value_type(expected)), NULL);
        check_coalesce(e);
        int live = meo_context->current_this_live;
        discover(e->right, INVALID, NULL);
        require_exception_value(e->right, e->token);
        meo_context->current_this_live = live;
        return;
    }
    if (short_circuit(e)) {
        discover(e->left, BOOL, NULL);
        check_operand(e->left, BOOL);
        FlowState saved = flow_begin_rhs(e);
        discover(e->right, BOOL, NULL);
        check_operand(e->right, BOOL);
        flow_restore(saved);
        return;
    }
    Type operand = inference_hint(e->left);
    if (!operand)
        operand = inference_hint(e->right);
    if (!operand && !comparison(e->token.text))
        operand = expected;
    Type left = operand;
    if (equal(e->token.text, "??")) {
        if (!operand)
            operand = numeric_default(e->right);
        left = nullable_type(base_value_type(operand));
    }
    discover(e->left, left, NULL);
    int equality = equal(e->token.text, "==") || equal(e->token.text, "!=");
    int fallback = equal(e->token.text, "??");
    if (fallback) check_coalesce(e);
    if (!equality && !fallback) check_operand(e->left, INVALID);
    if (left) check_number(e->left, base_value_type(left));
    discover(e->right, operand, NULL);
    if (!equality && !fallback) check_operand(e->right, INVALID);
    if (equality && (is_null_literal(e->left) || is_null_literal(e->right))) {
        Expression *other = is_null_literal(e->left) ? e->right : e->left;
        Type storage = expression_storage_type(other);
        if (!optional_slot(other, storage) && storage != WEAK && storage != EMBEDDED &&
            !is_native_pointer(storage)) {
            locate(e->token);
            fail("null comparison requires a nullable value");
        }
    }
    if (operand) check_number(e->right, base_value_type(operand));
    if (comparison(e->token.text) && !is_null_literal(e->left) && !is_null_literal(e->right)) {
        Type lhs = e->left->kind == LITERAL ? expression_value_type(e->left) : hint(e->left);
        if (lhs) {
            locate(e->token);
            require_comparison(lhs, e->token.text, 0);
            if (equality && struct_for_type(lhs)) {
                Type rhs = hint(e->right);
                if (rhs) require_equal_layout(lhs, rhs);
            }
        }
    }
    /* Probing for concatenation earlier can specialize generic operands
       at the default literal width before they receive their context. */
    if (equal(e->token.text, "+") && (operand == TEXT || hint(e->left) == TEXT || hint(e->right) == TEXT))
        e->text_concatenation = 1;
    if (!fallback && !comparison(e->token.text) && !e->text_concatenation) {
        Type lhs = hint(e->left);
        if (lhs) {
            locate(e->token);
            if (equal(e->token.text, "|") || equal(e->token.text, "&") || equal(e->token.text, "^")) {
                require_flags(lhs, e->token.text);
                Type rhs = expression_value_type(e->right);
                if (rhs) require_value_type(lhs, rhs, 0);
            } else
                require_arithmetic(lhs, e->token.text, 0);
        }
    }
}
