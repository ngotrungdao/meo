#include "sema_discovery.h"

/* A concrete collection parameter has the same invariant shape whether
   the caller supplied type arguments or inference filled them in. */
void collection_reference(Expression *input, Class *leaf, int tag, const char *role) {
    if (is_null_literal(input)) return;
    locate(input->token);
    Binding *source = object_binding(input);
    if (!weak_source_compatible(source, leaf, tag))
        fail("incompatible %s: expected %s, got %s", role, reference_type_name(leaf, tag),
             reference_type_name(source->class_type, source->list_type));
}

void require_embedded_member(Expression *arg, Class *leaf, int tag,
                             const char *role, const char *operation) {
    if (matches_embedded_constructor(arg, leaf, tag)) return;
    const char *name = reference_type_name(leaf, tag);
    if (equal(role, "list element")) {
        if (arg && arg->kind == NEW_OBJECT && !arg->runtime_type && arg->list_type == tag)
            fail("embedded list %s requires a constructor for '%s'", operation, name);
        fail("embedded list %s expects %snew %s(...)", operation,
             equal(operation, "add") ? "" : "an index and ", name);
    }
    if (equal(role, "map value"))
        fail("embedded map %s expects a key and new %s(...)", operation, name);
    fail("embedded collection key expects new %s(...)", name);
}

static void discover_member(Expression *arg, CollectionMember member, int storing,
                            const char *role, const char *operation) {
    if (member.type != WEAK && member.type != EMBEDDED) {
        discover_destination(arg, member.type, NULL, role);
        if (storing) require_callable_store(arg);
        return;
    }
    discover(arg, member.type, member.referent);
    locate(arg->token);
    if (storing && member.type == EMBEDDED) {
        require_embedded_member(arg, member.referent, member.child, role, operation);
        return;
    }
    if (is_null_literal(arg)) {
        if (storing) fail("cannot store null in a weak %s", role);
        return;
    }
    require_projection(arg);
    if (arg->kind == NEW_OBJECT)
        fail("expected a weak reference for %s, got a constructor", role);
    if (member.child)
        collection_reference(arg, member.referent, member.child, role);
    else
        checked_reference_source(arg, member.referent, member.child);
}

static void discover_set_arguments(Expression *e, int tag) {
    Expression *other = e->arguments, *destination = other->next;
    discover(other, WEAK, NULL);
    require_argument_ownership(other);
    collection_reference(other, NULL, tag, "set source");
    discover(destination, WEAK, NULL);
    require_argument_ownership(destination);
    if (map_type(tag)->key == EMBEDDED)
        embedded_set_destination(tag, destination);
    else
        collection_reference(destination, NULL, tag, "set destination");
}

/* Replacement has a removal alternative. Insertion and lookup have
   separate null rules in discover_member. */
static void check_replacement(Expression *value, CollectionMember item, int map) {
    if (item.type != WEAK || !is_null_literal(value)) return;
    locate(value->token);
    fail("cannot assign null to a weak entry; use %s", map ? "remove(key)" : "removeAt(index)");
}

/* Normalize custom access before sealing specializations. Use ordinary
   method argument staging, weak dispatch, effects and result cleanup. */
void discover_index(Expression *e, Statement *assignment) {
    discover(e->left, INVALID, NULL);
    IndexAccess access = resolve_index(e, assignment != NULL);
    e->lifetime_class = access.item.child ? NULL : access.item.referent;
    e->lifetime_embedded = !access.method && access.item.type == EMBEDDED;
    if (e->lifetime_embedded && !assignment)
        e->ownership = read_ownership(e, &(Binding){.type = EMBEDDED});
    if (access.array) {
        discover_value(e->right, INTEGER, NULL);
        if (assignment) discover_value(assignment->value, access.item.type, NULL);
        return;
    }
    Function *method = access.method;
    if (!method) {
        /* Indexed updates find an existing embedded key by identity.
           Only insert constructs a key. Weak keys can be stored on write. */
        int store_key = assignment && access.key.type != EMBEDDED;
        discover_member(e->right, access.key, store_key,
                        access.map ? "map key" : "list index", "index");
        if (assignment) check_replacement(assignment->value, access.item, access.map);
        if (assignment)
            discover_member(assignment->value, access.item, 1,
                            access.map ? "map value" : "list element", "index");
        return;
    }
    e->kind = METHOD;
    e->token.text = method->name.text;
    e->arguments = e->right;
    e->right = NULL;
    if (assignment) {
        if (assignment->assign_if_absent)
            require_conditional_target(NULL);
        e->indexed_write = 1;
        e->arguments->next = assignment->value;
        assignment->kind = INVOKE;
        assignment->destination = NULL;
        assignment->value = e;
    }
    discover_arguments(e->arguments, method, NULL);
    if (meo_context->effect_discovery) {
        Binding *receiver = object_binding(e->left);
        expose_callback_receiver(receiver);
        e->exact_receiver = receiver && sema_effects_exact_receiver(e, receiver);
        CallArgument *bound = bind_effect_arguments(e->arguments, method);
        sema_effects_call(e, method, bound);
    }
    flow_invalidate_receiver();
}

int discover_collection_call(Expression *e) {
    Binding *receiver = lookup_binding(e->left);
    int tag = receiver ? receiver->list_type : 0;
    if (!tag)
        return 0;
    if (map_or_set_tag(tag) && map_type(tag)->stream_value && equal(e->token.text, "insert")) {
        resolve_builtin_method(e, receiver);
        Expression *factory = e->arguments->next;
        discover_value(e->arguments, INTEGER, NULL);
        discover(factory->left, INVALID, NULL);
        if (factory->arguments) discover_value(factory->arguments, INTEGER, NULL);
        return 1;
    }
    require_meo_arguments(e->arguments);
    locate(e->token);
    BuiltinOperation op = resolve_builtin_method(e, receiver).operation;
    require_collection_arguments(e, tag, op);
    if (op == COLLECTION_SWAP) {
        list_swap_argument(e, receiver);
        discover(e->arguments, WEAK, NULL);
        return 1;
    }
    if (op == COLLECTION_UNION || op == COLLECTION_INTERSECTION || op == COLLECTION_DIFFERENCE) {
        discover_set_arguments(e, tag);
        return 1;
    }
    CollectionShape shape = collection_shape(tag, receiver->class_type);
    int list = list_tag(tag);
    int map = shape.count == 2;
    for (Expression *a = e->arguments; a; a = a->next) {
        int first = a == e->arguments;
        if (op == COLLECTION_JOIN) {
            discover_destination(a, TEXT, NULL, "join separator");
        } else if (list && first && (op == COLLECTION_INSERT || op == COLLECTION_REPLACE ||
                   op == COLLECTION_REMOVE_AT || op == COLLECTION_RESERVE)) {
            discover_destination(a, INTEGER, NULL, op == COLLECTION_RESERVE ? "list capacity" : "list index");
        } else {
            int storing = op == COLLECTION_ADD || op == COLLECTION_INSERT ||
                          (op == COLLECTION_REPLACE && (list || !first));
            const char *role = list ? "list element" : !map ? "set element" : first ? "map key" : "map value";
            if (list && op == COLLECTION_REPLACE)
                check_replacement(a, shape.members[0], 0);
            discover_member(a, shape.members[map && !first], storing, role, e->token.text);
        }
    }
    return 1;
}
