#include "sema_internal.h"
#include "flow.h"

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
            if (final_self(e)) {
                locate(e->token);
                fail("initialize final '%s' before exposing this", field->name);
            }
            /* Closure bodies have their own bindings. An actual capture of
               constructor this is forbidden by the ordinary capture checks. */
            for (Binding *p = e->lambda ? e->lambda->captures : NULL; p; p = p->next)
                if (equal(p->name, "this")) {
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

/* Only direct constructor assignments in permitted regions can initialize
   a final. Mark them before resolving writes. Actual path validation follows
   specialization, once switch coverage and closure captures are known. */
static int final_write(Statement *s, Binding *field) {
    Expression *d = s->destination;
    return s->kind == ASSIGN && d && d->kind == FIELD && final_self(d->left) &&
           equal(d->token.text, field->name);
}

static void mark_writes(Statement *s, Binding *field, int restricted) {
    for (; s; s = s->next) {
        if (final_write(s, field)) {
            if (restricted || s->assign_if_absent) {
                locate(s->token);
                fail("cannot reinitialize final '%s' declared on line %d", field->name, field->final_site->line);
            }
            s->destination->final_init = 1;
        }
        mark_writes(s->body, field, restricted || s->kind == WHILE || s->kind == FOR_IN || s->catches);
        mark_writes(s->alternative, field, restricted);
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            mark_writes(arm->body, field, restricted);
        for (CatchClause *c = s->catches; c; c = c->next)
            mark_writes(c->body, field, restricted);
        mark_writes(s->finally_body, field, 1);
    }
}

void prepare_final_fields(Function *ctor) {
    for (Binding *f = ctor->owner->fields; f; f = f->next)
        if (f->final_site) mark_writes(ctor->body, f, 0);
}

static int merge_finals(void *to, const void *from, size_t width) {
    (void)width;
    unsigned before = *(unsigned *)to;
    *(unsigned *)to |= *(const unsigned *)from;
    return before != *(unsigned *)to;
}

static FlowPath final_expression(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    if (*(unsigned *)path & FINAL_EMPTY) check_final_read(e, a->context);
    /* A failed evaluation cannot commit the destination write. */
    if (e) flow_join(a, errors, path);
    return path;
}

static FlowTest final_condition(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    final_expression(a, path, e, errors);
    return (FlowTest){flow_copy(a, path), path};
}

static FlowPath final_arm(FlowAnalysis *a, FlowPath path, Expression *subject,
                          SwitchArm *arms, SwitchPattern *pattern) {
    (void)subject;
    (void)arms;
    (void)pattern;
    return flow_copy(a, path);
}

static void final_return(FlowAnalysis *a, FlowPath path, Statement *s) {
    Binding *field = a->context;
    if (*(unsigned *)path & FINAL_EMPTY) {
        locate(s->token);
        fail("constructor returns before initializing final '%s'", field->name);
    }
}

static FlowPath final_statement(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    Binding *field = a->context;
    int write = final_write(s, field);
    final_expression(a, path, s->value, errors);
    final_expression(a, path, s->copy_fallback, errors);
    if (!write) final_expression(a, path, s->destination, errors);
    if (write) {
        if (*(unsigned *)path & FINAL_SET) {
            locate(s->token);
            fail("cannot reinitialize final '%s' declared on line %d", field->name, field->final_site->line);
        }
        *(unsigned *)path = FINAL_SET;
    }
    return path;
}

void verify_final_fields(Binding *fields, Function *ctor) {
    for (Binding *f = fields; f; f = f->next) {
        if (!f->final_site) continue;
        unsigned state = FINAL_EMPTY;
        FlowAnalysis analysis = {
            .context = f, .width = sizeof(state), .merge = merge_finals,
            .condition = final_condition, .expression = final_expression,
            .statement = final_statement, .arm = final_arm, .returning = final_return
        };
        FlowExits exits = {0};
        flow_sequence(&analysis, &state, ctor ? ctor->body : NULL, &exits);
        unsigned *after = exits.path[FLOW_NORMAL];
        if (after && (*after & FINAL_EMPTY)) {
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

void require_destination_type(Type expected, Type actual, int optional, const char *role) {
    const char *prefix = role ? role : "";
    const char *separator = role ? ": " : "";
    if (!has_nullable_storage(expected) && optional)
        fail("%s%sexpected non-null %s, got nullable %s", prefix, separator, type_name(expected), type_name(actual));
    if (actual != base_value_type(expected))
        fail("%s%sexpected %s, got %s", prefix, separator, type_name(expected), type_name(actual));
}

void require_value_type(Type expected, Type actual, int optional) {
    require_destination_type(expected, actual, optional, NULL);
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
    if (!send && access_class())
        check_class_record(endpoint->endpoint_message->type, LIST_NONE, call->token);
    if (!send && arg)
        fail("receive() and tryReceive() take no arguments; initialize a ReceiveResult<T> local");
    if (send && (!arg || arg->next || arg->argument_label))
        fail("%s requires one positional argument", method);
}

/* Set algebra returns observers of embedded identities. A null destination
   skips the operation and needs no handle conversion. */
int embedded_set_destination(int tag, Expression *destination) {
    if (is_null_literal(destination)) return tag;
    locate(destination->token);
    MapType *set = map_type(tag);
    Binding *target = object_binding(destination);
    MapType *result = map_or_set_tag(target->list_type) ? map_type(target->list_type) : NULL;
    if (!result || result->key != WEAK || result->value != VOID ||
        result->key_collection != set->key_collection || result->key_referent != set->key_referent)
        fail("embedded set algebra requires a weak set destination with the same element type");
    return target->list_type;
}

void require_collection_arguments(Expression *e, int tag, BuiltinOperation op) {
    if (op == COLLECTION_INDEX || op == COLLECTION_SWAP) return;
    Expression *args = e->arguments;
    if (op == COLLECTION_UNION || op == COLLECTION_INTERSECTION || op == COLLECTION_DIFFERENCE) {
        if (!args || !args->next || args->next->next)
            fail("%s expects a set and a destination set as positional arguments", e->token.text);
        return;
    }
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
