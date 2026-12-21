#include "sema_internal.h"

/* Immutable changes share their prefix with the incoming state. The
   compilation arena owns every entry. A null type hides an earlier proof. */
typedef struct FlowEntry {
    BindingId id;
    Class *narrowed;
    const struct FlowEntry *previous;
} FlowEntry;

FlowState current_flow;

static Class *lookup(FlowState state, BindingId id) {
    for (const FlowEntry *e = state.head; e; e = e->previous)
        if (e->id == id)
            return e->narrowed;
    return NULL;
}

Class *flow_narrowing(BindingId id) {
    return lookup(current_flow, id);
}

static void record(BindingId id, Class *type) {
    FlowEntry *entry = allocate(sizeof(*entry));
    *entry = (FlowEntry){id, type, current_flow.head};
    current_flow.head = entry;
}

static void forget(BindingId id) {
    if (flow_narrowing(id))
        record(id, NULL);
}

void flow_assignment(Expression *destination) {
    if (destination->kind == VARIABLE) {
        Binding *binding = find_local(destination->token.text);
        if (binding)
            forget(binding->id);
    }
}

void invalidate_assigned_smart_types(Statement *statement) {
    for (; statement; statement = statement->next) {
        if (statement->kind == ASSIGN)
            flow_assignment(statement->destination);
        invalidate_assigned_smart_types(statement->body);
        invalidate_assigned_smart_types(statement->alternative);
        invalidate_assigned_smart_types(statement->finally_body);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            invalidate_assigned_smart_types(arm->body);
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            invalidate_assigned_smart_types(clause->body);
    }
}

FlowBranch flow_begin_if(Expression *condition) {
    FlowBranch branch = {.entry = current_flow};
    if (condition->kind == TYPE_TEST && condition->left->kind == VARIABLE) {
        Binding *b = find_local(condition->left->token.text);
        if (b && b->type == WEAK && !b->list_type && b->class_type) {
            Class *tested = require_class(condition->token);
            Class *known = flow_narrowing(b->id);
            if (!reference_assignable(known ? known : b->class_type, tested))
                record(b->id, tested);
        }
    }
    return branch;
}

void flow_begin_else(FlowBranch *branch) {
    branch->then_exit = current_flow;
    current_flow = branch->entry;
}

/* Until reachability is tracked, either arm can invalidate an incoming
   proof. Only propagate writes. A branch-local test never escapes. */
static void apply_invalidations(FlowState arm, FlowState entry) {
    for (const FlowEntry *e = arm.head; e != entry.head; e = e->previous)
        if (!e->narrowed)
            forget(e->id);
}

void flow_end_if(FlowBranch branch) {
    FlowState alternative = current_flow;
    current_flow = branch.entry;
    apply_invalidations(branch.then_exit, branch.entry);
    apply_invalidations(alternative, branch.entry);
}
