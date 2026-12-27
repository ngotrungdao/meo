#include "sema_internal.h"

/* An index has no assignable optional slot, even for an optional element. */
void require_conditional_target(const Binding *binding) {
    if (!binding || binding->native_resource_contract.text ||
        (!has_nullable_storage(binding->type) && binding->type != WEAK))
        fail("conditional assignment requires a nullable variable or field");
}

/* The caller supplies resolved facts, never a C expression or output stream.
   Keep check points separate where V1 evaluates an argument before checking
   the following slot. */
void require_variable(const Binding *binding, const char *name) {
    if (!binding) fail("unknown variable '%s'", name);
}

Binding *assignment_local(Statement *s) {
    Binding *binding = find_local(s->token.text);
    require_variable(binding, s->token.text);
    if (equal(binding->name, "this"))
        fail("cannot reassign 'this'");
    if (resource_borrowed(binding)) fail("cannot replace a weak resource parameter");
    if (s->assign_if_absent && binding->type == OBJECT)
        fail("conditional assignment cannot replace a strong owner");
    return binding;
}

void require_local_write(Binding *binding) {
    require_reassignable(binding);
    if (binding->exception_value)
        fail("exception values are immutable");
}

void require_field_write(Expression *dest, Binding *binding) {
    require_reassignable(binding);
    if (!binding->native_resource_contract.text && !binding->static_member && !binding->declaring_class) {
        StructType *structure = struct_for_type(hint(dest->left));
        if (structure && structure->exception_type)
            fail("exception fields are immutable");
    }
}

void require_value_type(Type expected, Type actual, int optional) {
    if (!has_nullable_storage(expected) && optional)
        fail("expected non-null %s, got nullable %s", type_name(expected), type_name(actual));
    if (actual != base_value_type(expected))
        fail("expected %s, got %s", type_name(expected), type_name(actual));
}

void require_conversion_syntax(Expression *e) {
    if (e->type_arguments)
        fail("method '%s' is not generic", e->token.text);
    if (e->weak_access || e->arguments)
        fail("numeric conversion '%s' uses '.' and takes no arguments", e->token.text);
}

void require_default_constructor(Expression *argument) {
    if (argument)
        fail("this constructor expects no arguments");
}

void require_constructible(StructType *structure) {
    if (structure->native_opaque)
        fail("opaque C struct '%s' cannot be constructed", structure->name.text);
}

void require_field_argument(StructType *structure, Binding *field, Expression *arg) {
    if (structure->native_array_fields) {
        if (arg) fail("C structs with inline arrays require zero-argument construction");
        return;
    }
    if (field && !arg)
        fail("too few fields for '%s(...)'", structure->name.text);
    if (!field && arg)
        fail("too many fields for '%s(...)'", structure->name.text);
}

void require_callable_local(Binding *local) {
    if (local) fail("variable '%s' is not callable", local->name);
}

Function *require_function_target(Expression *e, Function *target) {
    if (target && !equal(e->token.text, "main")) return target;
    target = find_function(e->token);
    if (equal(e->token.text, "main") || !target)
        fail("unknown callable function '%s'", e->token.text);
    require_visible(e->token, target->exported);
    return target;
}

void require_callable_slot(StructType *callable, CallableParameter *parameter, Expression *argument) {
    if ((parameter == NULL) != (argument == NULL))
        fail("callable argument count does not match '%s'", callable->name.text);
    if (argument && argument->argument_label)
        fail("callable arguments do not have names");
}

void require_collection_arguments(Expression *e, int tag, BuiltinOperation op) {
    if (op == COLLECTION_INDEX || op == COLLECTION_SWAP || op == COLLECTION_UNION ||
        op == COLLECTION_INTERSECTION || op == COLLECTION_DIFFERENCE) return;
    Expression *args = e->arguments;
    if (map_or_set_tag(tag)) {
        unsigned count = 0;
        for (Expression *arg = args; arg; arg = arg->next) ++count;
        unsigned expected = op == COLLECTION_INSERT || op == COLLECTION_REPLACE ? 2 :
            op == COLLECTION_REMOVE || op == COLLECTION_CONTAINS || op == COLLECTION_ADD ? 1 : 0;
        if (count != expected)
            fail("%s method '%s' expects %u argument(s)", map_type(tag)->value == VOID ? "set" : "map",
                 e->token.text, expected);
        return;
    }
    int one = args && !args->next;
    if (op == COLLECTION_RESERVE && !one)
        fail("reserve expects one positional capacity argument");
    if ((op == COLLECTION_COUNT || op == COLLECTION_EMPTY || op == COLLECTION_CAPACITY ||
         op == COLLECTION_CLEAR) && args)
        fail("list method '%s' expects no arguments", e->token.text);
    if ((op == COLLECTION_CONTAINS || op == COLLECTION_INDEX_OF || op == COLLECTION_LAST_INDEX_OF ||
         op == COLLECTION_REMOVE || op == COLLECTION_REMOVE_ALL) && !one)
        fail("%s expects one positional search value", e->token.text);
    if (!stored_list(tag)) return;
    if ((op == COLLECTION_ADD || op == COLLECTION_REMOVE_AT) && !one)
        fail("'%s' expects one argument", e->token.text);
    if (op == COLLECTION_PRUNE && args)
        fail("removeExpired expects no arguments");
    if (op == COLLECTION_JOIN && !one)
        fail("join expects one positional string separator");
    if ((op == COLLECTION_INSERT || op == COLLECTION_REPLACE) &&
        (!args || !args->next || args->next->next))
        fail("%s expects an index and a value as positional arguments", e->token.text);
}
