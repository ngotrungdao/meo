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
        checked_float_literal(text, type);
    } else if (is_integer_type(type) && !has_fractional_literal(number)) {
        checked_integer_literal(text, type, negative);
    }
}

/* Weak destinations require an explicit projection from owned storage. */
void require_projection(Expression *e) {
    if (!e) return;
    if (e->kind == SWITCH_EXPRESSION) {
        for (SwitchArm *a = e->switch_arms; a; a = a->next)
            require_projection(a->result);
    } else if (e->kind == BINARY && equal(e->token.text, "??")) {
        require_projection(e->left);
        require_projection(e->right);
    } else if (projection_storage(e)) {
        locate(e->token);
        fail("strong or embedded source requires '&' for a weak observation");
    }
}

void check_weak_input(Expression *e, Class *owner) {
    if (!owner || !e || is_null_literal(e)) return;
    locate(e->token);
    checked_reference_source(e, owner, 0);
}

/* A projection changes ownership only. Every collection dimension and
   element type must still match the destination, including on assignment. */
void check_weak_destination(Expression *value, Class *owner, int list_type) {
    if (!value || is_null_literal(value)) return;
    if (!list_type) {
        require_projection(value);
        check_weak_input(value, owner);
        return;
    }
    if (value->kind == SWITCH_EXPRESSION) {
        for (SwitchArm *arm = value->switch_arms; arm; arm = arm->next)
            check_weak_destination(arm->result, owner, list_type);
        return;
    }
    if (value->kind == BINARY && equal(value->token.text, "??")) {
        check_weak_destination(value->left, owner, list_type);
        check_weak_destination(value->right, owner, list_type);
        return;
    }
    require_projection(value);
    locate(value->token);
    checked_reference_source(value, owner, list_type);
}

Binding *checked_type_operand(Expression *e) {
    if (is_null_literal(e->left)) return NULL;
    Binding *binding = object_binding(e->left);
    if (binding->list_type || !binding->class_type)
        fail("%s source must be a class or interface reference", e->kind == CAST ? "cast" : "type test");
    return binding;
}

void require_exception_value(Expression *e, Token token) {
    locate(token);
    require_exception_type(expression_value_type(e));
}

/* Read only after discovery, at the use site. Never store a promoted
   type on a shared syntax node. Only a literal tree can take its width
   from the destination. Typed expressions keep their resolved type. */
static Type value_at_use(Expression *e, Type context) {
    Type numeric = numeric_default(e);
    Type base = base_value_type(context);
    if (numeric && (is_float_type(base) || (is_integer_type(base) && numeric == INTEGER)))
        return base;
    return expression_value_type(e);
}

static void check_value_at_use(Expression *e, Type expected, const char *role) {
    Type actual = value_at_use(e, expected);
    if (!actual) return; /* Contextual callable and native adapter inputs. */
    if (value_relation(expected, base_value_type(actual), has_nullable_storage(actual)) != VALUE_MATCH) {
        locate(e->token);
        require_destination_type(expected, base_value_type(actual), has_nullable_storage(actual), role);
    }
}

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
    if (e->kind == VARIABLE && !find_local(e->token.text)) {
        StructType *signature = struct_for_type(base_value_type(expected));
        if (signature && signature->callable_type) return;
        require_variable(NULL, e->token.text);
    }
    if (e->kind == FIELD && e->callable_target) return;
    if (e->kind == SWITCH_EXPRESSION) return; /* Checked in each arm's scope. */
    if (e->kind == NEW_OBJECT) {
        locate(e->token);
        fail("%s%sexpected %s, got a constructor", role ? role : "", role ? ": " : "", type_name(expected));
    }
    check_value_at_use(e, expected, role);
}

void discover_value(Expression *e, Type expected, Class *weak) {
    discover_destination(e, expected, weak, NULL);
}

/* Only callers with a validated resource/native transfer contract use this
   adapter. Authorization is for this exact syntax node, not its descendants. */
void discover_transfer_value(Expression *e, Type expected, Class *weak) {
    Expression *previous = set_transfer_context(e);
    discover_value(e, expected, weak);
    set_transfer_context(previous);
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
    int shift = shift_operator(e->token.text);
    Type operand = inference_hint(e->left);
    if (!operand && !shift)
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
    if (!fallback && !(equality && is_null_literal(e->left))) check_operand(e->left, INVALID);
    if (left) check_number(e->left, base_value_type(left));
    /* Capture the left read before the right operand can change flow.
       A comparison's context describes operands, never its bool result. */
    int null_test = equality && (is_null_literal(e->left) || is_null_literal(e->right));
    Type context = operand ? base_value_type(operand) : numeric_default(e);
    if (!context && has_fractional_literal(e)) context = FLOAT;
    Type lhs = fallback ? expression_storage_type(e->left) :
               null_test ? INVALID : value_at_use(e->left, context);
    if (shift) {
        discover(e->right, INVALID, NULL);
        check_operand(e->right, INVALID);
        locate(e->token);
        if (lhs) bit_layout(lhs, e->token.text);
        Type count = expression_value_type(e->right);
        if (count) bit_layout(count, e->token.text);
        if (lhs) check_shift_count(e, lhs);
        return;
    }
    discover(e->right, operand, NULL);
    if (!fallback && !(equality && is_null_literal(e->right))) check_operand(e->right, INVALID);
    if (null_test) {
        Expression *other = is_null_literal(e->left) ? e->right : e->left;
        Type storage = expression_storage_type(other);
        if (storage != WEAK && storage != EMBEDDED &&
            !is_native_pointer(storage)) {
            locate(e->token);
            fail("null comparison requires a weak reference or native pointer");
        }
    }
    if (operand) check_number(e->right, base_value_type(operand));
    if (null_test) return;
    if (fallback) {
        if (has_nullable_storage(lhs) && !is_null_literal(e->right))
            check_value_at_use(e->right, lhs, NULL);
        return;
    }
    if (!lhs) return;
    Type base = base_value_type(lhs);
    const char *op = e->token.text;
    locate(e->token);
    if (comparison(op)) {
        require_comparison(base, op, !equality && has_nullable_storage(lhs));
        if (equality && struct_for_type(base)) {
            Type rhs = hint(e->right);
            if (rhs) require_equal_layout(base, base_value_type(rhs));
        }
    } else if (equal(op, "+") && (base == TEXT || hint(e->right) == TEXT)) {
        /* Resolve the operands before marking a concatenation. A string
           destination alone cannot turn numeric addition into text. */
        e->text_concatenation = 1;
        require_value_type(TEXT, base, 0);
    } else if (bit_operator(op)) {
        bit_layout(base, op);
    } else {
        require_arithmetic(base, op, 0);
    }
    check_value_at_use(e->right, base, NULL);
}
