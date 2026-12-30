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

/* Each bit represents a possible assignment count on a live path.
   A terminated path contributes nothing at the next join. */
enum { FINAL_EMPTY = 1, FINAL_SET = 2 };

static int final_self(Expression *e) {
    return e && e->kind == VARIABLE && equal(e->token.text, "this");
}

static void check_final_read(Expression *e, Binding *field) {
    for (; e; e = e->next) {
        if (e->kind == FIELD && final_self(e->left)) {
            if (equal(e->token.text, field->name)) {
                locate(e->token);
                fail("read before initialization of final '%s'", field->name);
            }
        } else {
            if (final_self(e) || e->lambda) {
                locate(e->token);
                fail("initialize final '%s' before exposing this", field->name);
            }
            check_final_read(e->left, field);
        }
        check_final_read(e->right, field);
        check_final_read(e->arguments, field);
        for (SwitchArm *a = e->switch_arms; a; a = a->next) check_final_read(a->result, field);
    }
}

static unsigned final_paths(Statement *s, Binding *field, unsigned state, int repeated) {
    for (; s && state; s = s->next) {
        Expression *d = s->destination;
        int write = s->kind == ASSIGN && d && d->kind == FIELD &&
                    final_self(d->left) && equal(d->token.text, field->name);
        if (state & FINAL_EMPTY) {
            check_final_read(s->value, field);
            if (!write) check_final_read(d, field);
        }
        locate(s->token);
        if (write) {
            if (repeated || (state & FINAL_SET) || s->assign_if_absent)
                fail("cannot reinitialize final '%s' declared on line %d", field->name, field->final_site->line);
            d->final_init = 1;
            state = FINAL_SET;
        } else if (s->kind == RETURN) {
            if (state & FINAL_EMPTY) fail("constructor returns before initializing final '%s'", field->name);
            return 0;
        } else if (s->kind == THROW || s->kind == RETHROW) {
            return 0;
        } else if (s->kind == IF) {
            unsigned yes = final_paths(s->body, field, state, repeated);
            state = yes | final_paths(s->alternative, field, state, repeated);
        } else if (s->kind == BLOCK) {
            state = final_paths(s->body, field, state, repeated);
        } else if (s->kind == SWITCH) {
            unsigned joined = 0;
            int fallback = 0;
            for (SwitchArm *a = s->switch_arms; a; a = a->next) {
                if (!a->pattern || a->pattern->kind == SWITCH_DEFAULT) fallback = 1;
                joined |= final_paths(a->body, field, state, repeated);
            }
            state = joined | (fallback ? 0 : state);
        } else if (s->kind == TRY) {
            unsigned normal = final_paths(s->body, field, state, repeated || s->catches != NULL);
            for (CatchClause *c = s->catches; c; c = c->next)
                normal |= final_paths(c->body, field, state, repeated);
            if (s->finally_body) final_paths(s->finally_body, field, state | normal, 1);
            state = normal;
        } else {
            final_paths(s->body, field, state, 1);
            for (SwitchArm *a = s->switch_arms; a; a = a->next) final_paths(a->body, field, state, 1);
        }
    }
    return state;
}

void verify_final_fields(Binding *fields, Function *ctor) {
    for (Binding *f = fields; f; f = f->next) {
        if (!f->final_site) continue;
        if (!ctor || (final_paths(ctor->body, f, FINAL_EMPTY, 0) & FINAL_EMPTY)) {
            locate(*f->final_site);
            fail("constructor must initialize final '%s' on every successful path", f->name);
        }
    }
}

static void reject_final(Binding *binding) {
    if (binding && binding->captured_snapshot && !binding->final_site)
        fail("cannot modify captured binding '%s'; copy it into a local first", binding->name);
    if (binding && binding->final_site)
        fail("cannot modify final '%s' declared at %s:%d", binding->name,
             binding->final_site->path, binding->final_site->line);
}

void require_mutable_path(Expression *dest) {
    while (dest) {
        if (dest->final_read)
            fail("cannot modify module final '%s'", dest->token.text);
        if (dest->kind == INDEX) {
            dest = dest->left;
            continue;
        }
        if (dest->kind != FIELD) break;
        Binding *field = resolve_field(dest);
        if (!field) return;
        reject_final(field);
        if (field->static_member || field->declaring_class) return;
        dest = dest->left;
    }
    if (dest && dest->kind == VARIABLE) reject_final(find_local(dest->token.text));
}

void require_local_write(Binding *binding) {
    reject_final(binding);
    require_reassignable(binding);
    if (binding->exception_value)
        fail("exception values are immutable");
}

void require_field_write(Expression *dest, Binding *binding) {
    if (!dest->final_init) reject_final(binding);
    if (!binding->static_member && !binding->declaring_class) require_mutable_path(dest->left);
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

/* During inference the field has a pattern but no concrete collection tag yet. */
void require_struct_collection(Binding *field, Expression *arg) {
    locate(arg->token);
    if (arg->kind != NEW_OBJECT || !arg->list_type || arg->arguments ||
        (field->list_type && !matches_embedded_constructor(arg, field->class_type, field->list_type)))
        fail("embedded struct field '%s' requires a matching new collection or null", field->name);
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
    if (field && field->type == EMBEDDED && !is_null_literal(arg))
        require_struct_collection(field, arg);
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
    if (argument && argument->argument_label) {
        locate(argument->argument_label_token ? *argument->argument_label_token : argument->token);
        fail("callable arguments do not have names");
    }
}

void require_channel_operation(Expression *call, Binding *local, StructType *endpoint) {
    const char *method = call->token.text;
    Expression *arg = call->arguments;
    if (call->type_arguments || call->weak_access)
        fail("channel operations require an ordinary method call");
    if (!endpoint) {
        if (local->type != OBJECT || arg)
            fail("channel owner operations require a strong local and no arguments");
        if (!equal(method, "sender") && !equal(method, "receiver") && !equal(method, "close"))
            fail("Channel<T> supports sender(), receiver() and close()");
        return;
    }
    int send = endpoint->sender;
    if (!equal(method, send ? "send" : "receive") && !equal(method, send ? "trySend" : "tryReceive"))
        fail("invalid operation '%s' for %s endpoint", method, send ? "sender" : "receiver");
    if (!send && arg)
        fail("receive() and tryReceive() take no arguments; initialize a ReceiveResult<T> local");
    if (send && (!arg || arg->next || arg->argument_label))
        fail("%s requires one positional argument", method);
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
