#include "sema_internal.h"
#include "flow.h"
#include <string.h>

/* Each successful test creates one immutable read view. A null read
   masks the entire set after a store. Declarations are never modified. */
typedef struct FlowEntry {
    BindingId id;
    Binding *read;
    const struct FlowEntry *previous;
    int local_target;
} FlowEntry;


static const FlowEntry *fact(FlowState state, BindingId id) {
    for (const FlowEntry *e = state.head; e; e = e->previous)
        if (e->id == id) return e;
    return NULL;
}

static Binding *effective_read(FlowState state, BindingId id) {
    const FlowEntry *e = fact(state, id);
    return e ? e->read : NULL;
}

static int local_target(FlowState state, BindingId id) {
    const FlowEntry *e = fact(state, id);
    return e && e->local_target;
}

Binding *flow_read(Binding *declared) {
    if (!declared || declared->type != WEAK || !declared->id) return declared;
    Binding *read = effective_read(meo_context->current_flow, declared->id);
    return read ? read : declared;
}

int binding_assignable(Binding *source, Class *expected) {
    if (reference_assignable(source->class_type, expected)) return 1;
    for (const TypeView *v = source->other_views; v; v = v->next)
        if (reference_assignable(v->type, expected)) return 1;
    return 0;
}

static void record_fact(BindingId id, Binding *read, int local) {
    FlowEntry *entry = allocate(sizeof(*entry));
    *entry = (FlowEntry){id, read, meo_context->current_flow.head, local};
    meo_context->current_flow.head = entry;
}

static void record(BindingId id, Binding *read) {
    record_fact(id, read, local_target(meo_context->current_flow, id));
}

static void refine(Binding *declared, Class *tested) {
    Binding *known = flow_read(declared);
    if (binding_assignable(known, tested)) return;
    Binding *read = allocate(sizeof(*read));
    *read = *known;
    /* A proven concrete subtype keeps dispatch priority over an
       additional interface. Otherwise use the direct test as before. */
    Class *extra = known->class_type;
    if (known != declared && !extra->interface_type && tested->interface_type)
        extra = tested;
    else
        read->class_type = tested;
    if (!reference_assignable(read->class_type, extra)) {
        TypeView *view = allocate(sizeof(*view));
        *view = (TypeView){extra, known->other_views};
        read->other_views = view;
    }
    record(declared->id, read);
}

/* A presence proof points at its declaration. The payload is still
   stored in the original nullable slot, including for managed values. */
int flow_present(Binding *binding) {
    return binding && has_nullable_storage(binding->type) && binding->id &&
           effective_read(meo_context->current_flow, binding->id) != NULL;
}

/* A use may have a narrower type than its storage. This projection never
   changes the declared type or extends a weak target's lifetime. */
Type flow_read_type(Binding *local) {
    if (!local) return INVALID;
    return flow_present(local) ? base_value_type(local->type) : local->type;
}

static Binding *received_test(Expression *status, Expression *member) {
    if (!status || status->kind != FIELD || !equal(status->token.text, "status") ||
        status->left->kind != VARIABLE || !member || member->kind != FIELD ||
        !equal(member->token.text, "Received") || member->left->kind != VARIABLE ||
        !equal(member->left->token.text, "ChannelStatus") || find_local("ChannelStatus")) return NULL;
    Binding *b = find_local(status->left->token.text);
    StructType *s = b ? struct_for_type(b->type) : NULL;
    return s && s->receive_payload ? b : NULL;
}

/* NULL binding means a non-local receiver. Completion queries the same
   branch fact as field discovery, without producing a diagnostic. */
int receive_member_available(StructType *result, const char *name, Binding *binding) {
    return !result || !result->receive_payload || !equal(name, "value") ||
           (binding && binding->type == result->type && binding->id &&
            effective_read(meo_context->current_flow, binding->id));
}

void require_received(Expression *field) {
    if (!equal(field->token.text, "value")) return;
    Expression *receiver = field->left;
    Binding *binding = receiver->kind == VARIABLE ? find_local(receiver->token.text) : NULL;
    Type type = binding ? binding->type : hint(receiver);
    if (receive_member_available(struct_for_type(base_value_type(type)), field->token.text, binding)) return;
    locate(field->token);
    if (!binding)
        fail("bind ReceiveResult to a local and check its status against ChannelStatus.Received before reading value");
    fail("check '%s.status == ChannelStatus.Received' before reading value", binding->name);
}

static void prove_present(Binding *binding) {
    if (!flow_present(binding)) record(binding->id, binding);
}

static void forget(BindingId id) {
    const FlowEntry *e = fact(meo_context->current_flow, id);
    if (e && (e->read || e->local_target)) record_fact(id, NULL, 0);
}

/* Invalidate only the transient receiver proof. Local presence facts
   belong to their bindings. Aliases always require a fresh target load. */
void flow_invalidate_receiver(void) {
    meo_context->current_this_live = 0;
}

int flow_live_receiver(Expression *receiver) {
    return meo_context->current_this_live && receiver->kind == VARIABLE && equal(receiver->token.text, "this");
}

/* Calls can replace an embedded receiver, even without suspension.
   They cannot rebind the caller's local slots. Weak views retain their
   type, never a guarantee that their targets still exist. */
int flow_receiver_boundary(Expression *e) {
    return e->kind == CALL || e->kind == METHOD || e->kind == AWAIT;
}

/* Only a stable local can use a presence proof for a nullable record.
   Leave unresolved names (module qualifiers and static receivers) alone. */
void require_field_receiver(Expression *parent) {
    if (parent->kind != VARIABLE) return;
    Binding *local = find_local(parent->token.text);
    if (!local || !nullable_structure(local->type)) return;
    if (flow_read_type(local) == local->type)
        fail("use a fallback before accessing a field of a nullable struct result");
}

/* Follow only ownership edges. A weak field or an ordinary callable
   field can refer to an unrelated owner outside the returning frame. */
int flow_local_target(Expression *value) {
    if (!value) return 0;
    if (value->kind == SWITCH_EXPRESSION) {
        if (!value->switch_arms) return 0;
        for (SwitchArm *arm = value->switch_arms; arm; arm = arm->next)
            if (!flow_local_target(arm->result)) return 0;
        return 1;
    }
    if (value->kind == BINARY && equal(value->token.text, "??"))
        return flow_local_target(value->left) && flow_local_target(value->right);
    if (value->kind == VARIABLE && !value->token.qualified) {
        Binding *b = find_local(value->token.text);
        return b && (b->owned_here || local_target(meo_context->current_flow, b->id));
    }
    if (value->kind == CAST || value->kind == PROJECT_WEAK) return flow_local_target(value->left);
    if (value->kind == INDEX && flow_local_target(value->left))
        return resolve_index(value, 0).item.type == EMBEDDED;
    if (value->kind != FIELD || !flow_local_target(value->left)) return 0;
    if (value->callable_target) return 1;
    Binding *parent = lookup_binding(value->left);
    Binding *field = parent ? find_field(parent->class_type, value->token.text) : NULL;
    return field && field->type == EMBEDDED;
}

static int stores_local_target(Binding *dest, Expression *value) {
    if (!dest || !value || dest->owned_here) return 0;
    StructType *type = struct_for_type(dest->type);
    return (dest->type == WEAK || (type && type->callable_type)) && flow_local_target(value);
}

/* Compute the source proof before killing the old destination fact.
   A probe during loop convergence must not specialize the real call. */
static int stores_present(Binding *dest, Expression *value) {
    if (!has_nullable_storage(dest->type) || !value || is_null_literal(value)) return 0;
    Type rhs = flow_expression_type(value);
    return rhs && rhs != VOID && rhs != WEAK && rhs != EMBEDDED && !has_nullable_storage(rhs);
}

/* An absent-only write can skip the RHS, so an existing presence proof
   survives even when that RHS alone would not establish presence. */
static void store_presence(Binding *dest, Expression *value, int conditional) {
    if (stores_present(dest, value)) prove_present(dest);
    else if (!conditional) forget(dest->id);
}

void flow_local_initializer(Binding *dest, Expression *value) {
    if (has_nullable_storage(dest->type)) store_presence(dest, value, 0);
    if (stores_local_target(dest, value)) record_fact(dest->id, NULL, 1);
}

void flow_stored(Statement *statement) {
    Expression *dest = statement->destination;
    if (dest->kind != VARIABLE) return;
    Binding *binding = find_local(dest->token.text);
    if (binding && has_nullable_storage(binding->type)) {
        store_presence(binding, statement->value, statement->assign_if_absent);
        return;
    }
    if (binding) {
        /* Read the source proof before killing the destination, even for x = x. */
        int local = (!statement->assign_if_absent || local_target(meo_context->current_flow, binding->id)) &&
                    stores_local_target(binding, statement->value);
        forget(binding->id);
        if (local) record_fact(binding->id, NULL, 1);
    }
}

int short_circuit(Expression *e) {
    return e->kind == BINARY && (equal(e->token.text, "&&") || equal(e->token.text, "||"));
}

static int boolean_literal(Expression *e) {
    if (e->kind != LITERAL) return 0;
    return equal(e->token.text, "true") ? 1 : equal(e->token.text, "false") ? -1 : 0;
}

/* Normalize only comparisons against a literal. The other operand still
   runs exactly once, in source order, in the generated program. */
Expression *boolean_operand(Expression *e, int *invert) {
    if (e->kind == LOGICAL_NOT) {
        *invert = 1;
        return e->left;
    }
    if (e->kind != BINARY || !(equal(e->token.text, "==") || equal(e->token.text, "!=")))
        return NULL;
    int value = boolean_literal(e->right);
    Expression *operand = e->left;
    if (!value) {
        value = boolean_literal(e->left);
        operand = e->right;
    }
    if (!value) return NULL;
    *invert = equal(e->token.text, "!=") ^ (value < 0);
    return operand;
}

typedef struct {
    FlowState state;
    int impossible;
} Outcome;
typedef struct { Outcome yes, no; } Outcomes;

/* A positive test proves a referent type, never continued liveness.
   Even a redundant test may fail after expiry. Only unrelated concrete
   classes make the positive edge impossible under single inheritance. */
int runtime_types_overlap(Class *a, Class *b) {
    return a->interface_type || b->interface_type || is_subclass(a, b) || is_subclass(b, a);
}

static int conflicts(Binding *known, Class *tested) {
    if (tested->interface_type) return 0;
    TypeView first = {known->class_type, known->other_views};
    for (const TypeView *v = &first; v; v = v->next)
        if (!runtime_types_overlap(v->type, tested)) return 1;
    return 0;
}

/* Intersect the final views of a changed binding. Earlier entries may
   describe a different object, even if the name and declaration match. */
static void intersect_views(Binding *declared, Binding *left, Binding *right) {
    if (has_nullable_storage(declared->type) || (struct_for_type(declared->type) && struct_for_type(declared->type)->receive_payload)) {
        prove_present(declared);
        return;
    }
    TypeView first = {left->class_type, left->other_views};
    for (const TypeView *v = &first; v; v = v->next) {
        for (Class *base = v->type; base; base = base->base) {
            if (binding_assignable(right, base)) {
                refine(declared, base);
                break;
            }
            for (InterfaceLink *link = base->interfaces; link; link = link->next)
                if (binding_assignable(right, link->type)) refine(declared, link->type);
        }
    }
}

/* Both condition alternatives and statement arms share a prefix. Drop
   stale incoming facts before rebuilding the intersection for changed IDs. */
static Outcome common(Outcome entry, Outcome a, Outcome b) {
    if (a.impossible && b.impossible) return (Outcome){entry.state, 1};
    if (a.impossible) return b;
    if (b.impossible || a.state.head == b.state.head) return a;
    meo_context->current_flow = entry.state;
    FlowState arms[] = {a.state, b.state};
    for (int i = 0; i < 2; ++i) {
        for (const FlowEntry *e = arms[i].head; e != entry.state.head; e = e->previous) {
            if (fact(arms[i], e->id) != e) continue;
            int local = local_target(a.state, e->id) && local_target(b.state, e->id);
            Binding *left = effective_read(a.state, e->id);
            Binding *right = effective_read(b.state, e->id);
            forget(e->id);
            if (local) record_fact(e->id, NULL, 1);
            if (!left || !right) continue;
            Binding *declared = find_local_declaration(e->id);
            if (!declared || find_local(declared->name) != declared) continue;
            intersect_views(declared, left, right);
        }
    }
    return (Outcome){meo_context->current_flow, 0};
}

/* Left-associative chains revisit each prefix when analyzing the next
   operand. Reuse it only in the same lexical scope and input snapshot.
   Fresh binding objects separate discovery, lowering and repeated finally. */
typedef struct ConditionCache {
    Binding *scope;
    Outcome input;
    Outcomes result;
} ConditionCache;

static Outcomes split(Expression *e, Outcome input) {
    int invert;
    Expression *operand = boolean_operand(e, &invert);
    if (operand) {
        Outcomes t = split(operand, input);
        return invert ? (Outcomes){t.no, t.yes} : t;
    }
    if (short_circuit(e)) {
        ConditionCache *cache = e->condition_cache;
        if (cache && cache->scope == meo_context->locals && cache->input.state.head == input.state.head &&
            cache->input.impossible == input.impossible)
            return cache->result;
        Outcomes left = split(e->left, input);
        int both = equal(e->token.text, "&&");
        Outcomes right = split(e->right, both ? left.yes : left.no);
        if (both) right.no = common(input, left.no, right.no);
        else right.yes = common(input, left.yes, right.yes);
        if (!cache) e->condition_cache = cache = allocate(sizeof(*cache));
        *cache = (ConditionCache){meo_context->locals, input, right};
        return right;
    }
    Outcomes t = {input, input};
    int literal = boolean_literal(e);
    if (literal > 0) t.no.impossible = 1;
    if (literal < 0) t.yes.impossible = 1;
    if (e->kind == BINARY && (equal(e->token.text, "==") || equal(e->token.text, "!="))) {
        Binding *received = received_test(e->left, e->right);
        if (!received) received = received_test(e->right, e->left);
        if (received && received->id) {
            meo_context->current_flow = input.state;
            prove_present(received);
            Outcome *success = equal(e->token.text, "==") ? &t.yes : &t.no;
            success->state = meo_context->current_flow;
        }
        Expression *x = is_null_literal(e->left) ? e->right :
                        is_null_literal(e->right) ? e->left : NULL;
        Binding *b = x && x->kind == VARIABLE ? find_local(x->token.text) : NULL;
        if (b && b->id && has_nullable_storage(b->type)) {
            meo_context->current_flow = input.state;
            int unequal = equal(e->token.text, "!=");
            if (flow_present(b)) {
                Outcome *absent = unequal ? &t.no : &t.yes;
                absent->impossible = 1;
            } else {
                prove_present(b);
                Outcome *present = unequal ? &t.yes : &t.no;
                present->state = meo_context->current_flow;
            }
        }
    }
    if (e->kind == TYPE_TEST && e->left->kind == VARIABLE) {
        Binding *b = find_local(e->left->token.text);
        if (b && b->type == WEAK && !b->list_type && b->class_type) {
            meo_context->current_flow = input.state;
            Class *tested = require_class(e->token);
            if (conflicts(flow_read(b), tested)) t.yes.impossible = 1;
            else refine(b, tested);
            t.yes.state = meo_context->current_flow;
        }
    }
    return t;
}

/* Binding metadata is lexical. Each path carries only its changing proofs. */
typedef struct { FlowState entry, state; int receiver_live; } ProofPath;

static int covers(FlowState have, FlowState need) {
    if (have.head == need.head) return 1;
    for (Binding *b = meo_context->locals; b; b = b->next) {
        if (local_target(need, b->id) && !local_target(have, b->id)) return 0;
        Binding *required = effective_read(need, b->id);
        if (!required) continue;
        Binding *read = effective_read(have, b->id);
        if (read == required) continue;
        if (!read || !binding_assignable(read, required->class_type)) return 0;
        for (const TypeView *v = required->other_views; v; v = v->next)
            if (!binding_assignable(read, v->type)) return 0;
    }
    return 1;
}

static int merge_proofs(void *to, const void *from, size_t width) {
    (void)width;
    ProofPath *a = to;
    const ProofPath *b = from;
    int lost = a->receiver_live && !b->receiver_live;
    a->receiver_live &= b->receiver_live;
    if (covers(b->state, a->state)) return lost;
    a->state = common((Outcome){a->entry, 0}, (Outcome){a->state, 0},
                      (Outcome){b->state, 0}).state;
    return 1;
}

/* A region owns one merged state per possible failure type. INVALID
   denotes an open set (for example a call without a known effect). */
typedef struct Failure {
    Type type;
    ProofPath path;
    struct Failure *next;
} Failure;

typedef struct {
    Binding *outer;
    Failure *pending;
    ProofPath checkpoint;
} Region;

typedef struct HandlerEntry {
    CatchClause *clause;
    FlowState state;
    struct HandlerEntry *next;
} HandlerEntry;

typedef struct {
    Statement *root;
    FlowPlan *plan;
    Region *region;
    Failure *caught;
} ProofContext;

void flow_enter_region(FlowState entry) {
    meo_context->current_flow = entry;
    flow_invalidate_receiver();
}

void flow_enter_handler(FlowPlan plan, CatchClause *clause) {
    for (HandlerEntry *h = plan.handlers; h; h = h->next)
        if (h->clause == clause) {
            flow_enter_region(h->state);
            return;
        }
    flow_enter_region(plan.cleanup);
}

static ProofPath region_path(Region *region, ProofPath path) {
    Binding *inner = meo_context->locals;
    FlowState saved = meo_context->current_flow;
    meo_context->current_flow = path.state;
    flow_pop_locals(region->outer);
    path.state = meo_context->current_flow;
    meo_context->locals = inner;
    meo_context->current_flow = saved;
    return path;
}

static void failure(FlowAnalysis *a, ProofPath path, FlowPath *errors, Type type) {
    ProofContext *ctx = a->context;
    Region *r = ctx->region;
    if (!r) {
        flow_join(a, errors, &path);
        return;
    }
    path = region_path(r, path);
    for (Failure *f = r->pending; f; f = f->next) {
        if (f->type == type) {
            merge_proofs(&f->path, &path, sizeof(path));
            return;
        }
    }
    Failure *f = allocate(sizeof(*f));
    *f = (Failure){type, path, r->pending};
    r->pending = f;
}

static Type builtin_failure(const char *name) {
    StructType *type = find_struct((Token){NAME, name});
    return type ? type->type : INVALID;
}

static void allocation_failure(FlowAnalysis *a, ProofPath path, FlowPath *errors) {
    failure(a, path, errors, builtin_failure("OutOfMemoryException"));
}

/* Simple reads and tests cannot transfer control to a catch. Calls,
   computed receivers and other compound expressions may fail before
   producing their result. Cancellation and fatal exits bypass catches. */
static int simple_read(Expression *e) {
    if (!e) return 0;
    if (e->kind == NEGATE && e->left->kind == LITERAL) e = e->left;
    return (e->kind == VARIABLE && find_local(e->token.text)) ||
           (e->kind == LITERAL && e->token.kind != TEMPLATE);
}

/* Recognize only operations whose receiver identifies a built-in.
   User methods with the same spelling retain an open failure set. */
static int builtin_method(Expression *e, Type *error, int *static_enum) {
    Expression *receiver = e->left;
    const char *name = e->token.text;
    *static_enum = 0;
    *error = INVALID;
    if (receiver->kind == VARIABLE && !find_local(receiver->token.text)) {
        StructType *type = find_struct(receiver->token);
        if (!type || !type->enum_type || resolve_enum_static_method(e, type)) return 0;
        *static_enum = 1;
        if (equal(name, "fromInt64") || equal(name, "fromUInt64")) *error = builtin_failure("EnumConversionError");
        return 1;
    }
    if (!simple_read(receiver)) return 0;
    Type type = receiver->kind == VARIABLE
              ? base_value_type(find_local(receiver->token.text)->type)
              : expression_value_type(receiver);
    /* String methods dispatch to replaceable package functions. Their
       bodies may throw before the final return, just like qualified calls.
       Keep the failure set open so a caught path retains its cleanup. */
    if (type == TEXT) return 0;
    StructType *layout = struct_for_type(type);
    if (layout && layout->enum_type) {
        Type conversion = enum_integer_result(e);
        if (!conversion) return 0;
        if (!has_nullable_storage(conversion)) *error = builtin_failure("ConversionError");
        return 1;
    }
    Type result = primitive_method_result(e, type);
    if (!result) return 0;
    if (!has_nullable_storage(result) && result != TEXT && result != FLOAT &&
        !(result == FLOAT32 && type != FLOAT))
        *error = builtin_failure("ConversionError");
    return 1;
}

static void throw_errors(FlowAnalysis *a, ProofPath p, Expression *e, FlowPath *errors);

static void evaluation_errors(FlowAnalysis *a, ProofPath path, Expression *e, FlowPath *errors) {
    if (simple_read(e)) {
        /* Materializing a copy can allocate even when lookup cannot. */
        if (e->kind == VARIABLE) {
            Type type = base_value_type(find_local(e->token.text)->type);
            if (type == TEXT || type == OBJECT || type == WEAK || type >= FIRST_STRUCT)
                allocation_failure(a, path, errors);
        }
        return;
    }
    if (e->kind == TYPE_TEST && simple_read(e->left)) return;
    if (e->kind == BINARY && (equal(e->token.text, "==") || equal(e->token.text, "!=")) &&
        (is_null_literal(e->left) || is_null_literal(e->right)) &&
        simple_read(e->left) && simple_read(e->right)) return;
    int invert;
    Expression *operand = boolean_operand(e, &invert);
    if (operand) {
        evaluation_errors(a, path, operand, errors);
    } else if (short_circuit(e)) {
        evaluation_errors(a, path, e->left, errors);
        Outcomes left = split(e->left, (Outcome){path.state, 0});
        Outcome rhs = equal(e->token.text, "&&") ? left.yes : left.no;
        if (!rhs.impossible) {
            path.state = rhs.state;
            evaluation_errors(a, path, e->right, errors);
        }
    } else if (e->iterator_cursor && cursor_allocation_only(e->iterator_cursor)) {
        allocation_failure(a, path, errors);
    } else if (e->kind == METHOD) {
        Type error;
        int static_enum;
        if (!builtin_method(e, &error, &static_enum)) {
            failure(a, path, errors, INVALID);
            return;
        }
        if (!static_enum) evaluation_errors(a, path, e->left, errors);
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            evaluation_errors(a, path, arg, errors);
        if (error) failure(a, path, errors, error);
        allocation_failure(a, path, errors);
    } else if (e->kind == PROJECT_WEAK) {
        evaluation_errors(a, path, e->left, errors);
        allocation_failure(a, path, errors);
    } else if (e->kind == CAST) {
        evaluation_errors(a, path, e->left, errors);
        allocation_failure(a, path, errors);
        if (!e->cast_nullable)
            failure(a, path, errors, builtin_failure("InvalidCastException"));
    } else if (e->coalesce_throw_line) {
        evaluation_errors(a, path, e->left, errors);
        throw_errors(a, path, e->right, errors);
    } else if (e->kind == BINARY) {
        evaluation_errors(a, path, e->left, errors);
        evaluation_errors(a, path, e->right, errors);
        allocation_failure(a, path, errors);
    } else {
        failure(a, path, errors, INVALID);
    }
}

/* Protected exits pass through the existing catch and finally graph.
   Keep the entry proof only for expressions known to be local computations.
   In particular, an unrecognized access may dispatch user code. */
static int local_computation(Expression *e) {
    if (!e || simple_read(e)) return 1;
    switch (e->kind) {
    case NEGATE: case LOGICAL_NOT: case TYPE_TEST:
        return local_computation(e->left);
    case BINARY:
        return local_computation(e->left) && local_computation(e->right);
    default:
        return 0;
    }
}

static void evaluate_proofs(FlowAnalysis *a, ProofPath *p, Expression *e, FlowPath *errors) {
    if (p->receiver_live && !local_computation(e)) p->receiver_live = 0;
    evaluation_errors(a, *p, e, errors);
}

static void raise_proofs(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    ProofContext *ctx = a->context;
    ProofPath p = *(ProofPath *)path;
    if (s->kind == RETHROW) {
        if (!ctx->caught) failure(a, p, errors, INVALID);
        for (Failure *f = ctx->caught; f; f = f->next)
            failure(a, p, errors, f->type);
        return;
    }
    throw_errors(a, p, s->value, errors);
}

static void throw_errors(FlowAnalysis *a, ProofPath p, Expression *e, FlowPath *errors) {
    meo_context->current_flow = p.state;
    Type type = flow_expression_type(e);
    StructType *exception = struct_for_type(type);
    if (e->kind == CALL && exception && exception->exception_type &&
        find_struct(e->token) == exception) {
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            evaluate_proofs(a, &p, arg, errors);
    } else {
        evaluate_proofs(a, &p, e, errors);
    }
    /* Even a payload-free throw needs an exception record. */
    allocation_failure(a, p, errors);
    failure(a, p, errors, exception && exception->exception_type ? type : INVALID);
}

static FlowTest test_proofs(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    evaluate_proofs(a, path, e, errors);
    ProofPath *p = path;
    Outcomes t = split(e, (Outcome){p->state, 0});
    ProofPath *yes = t.yes.impossible ? NULL : flow_copy(a, p);
    if (yes) yes->state = t.yes.state;
    p->state = t.no.state;
    return (FlowTest){yes, t.no.impossible ? NULL : p};
}

static FlowPath expression_proofs(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    evaluate_proofs(a, path, e, errors);
    return path;
}

static void iteration_failure(FlowAnalysis *a, FlowPath entry, FlowPath *errors, IterationEffect effect) {
    /* Even an empty traversal can invoke user code before exhaustion. */
    ((ProofPath *)entry)->receiver_live = 0;
    ProofPath path = *(ProofPath *)entry;
    if (effect == ITER_CALL) failure(a, path, errors, INVALID);
    else allocation_failure(a, path, errors);
}

static FlowPath statement_proofs(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    /* Staging the receiver or RHS may fail. A committed local store
       reaches a handler only through a later failing operation. */
    Binding *dest = s->kind == ASSIGN && s->destination->kind == VARIABLE
                  ? find_local(s->destination->token.text) : NULL;
    ProofPath *p = path;
    meo_context->current_flow = p->state;
    if (dest && s->assign_if_absent && flow_present(dest)) return path;
    if (dest || s->kind == DECLARE || s->kind == OBSERVE || s->kind == INVOKE) {
        if (s->value) evaluate_proofs(a, p, s->value, errors);
    } else {
        p->receiver_live = 0;
        failure(a, *p, errors, INVALID);
    }
    if (s->kind == DECLARE || s->kind == OBSERVE || s->kind == OWN) {
        Class *owner;
        Type type = declaration_type(s, &owner);
        bind_declaration(s, type, owner);
        flow_local_initializer(meo_context->locals, s->value);
        p->state = meo_context->current_flow;
    } else if (s->kind == ASSIGN) {
        meo_context->current_flow = p->state;
        flow_stored(s);
        p->state = meo_context->current_flow;
        Region *r = ((ProofContext *)a->context)->region;
        if (r && dest) {
            ProofPath at_store = region_path(r, *p);
            merge_proofs(&r->checkpoint, &at_store, sizeof(at_store));
        }
    }
    return path;
}

/* Type nested subjects with the same declarations as discovery. Do not
   evaluate initializers or create runtime owners. Remove local proofs on
   every exit, including back edges, before merging into the outer scope. */
static void proof_scope(FlowAnalysis *a, FlowPath entry, Statement *body, FlowExits *out,
                        FlowScope scope) {
    SemanticScope outer = save_scope();
    flow_invalidate_receiver();
    if (scope.iteration) bind_iteration(scope.iteration);
    if (scope.pattern) bind_switch_pattern(scope.pattern);
    if (scope.handler) bind_catch(scope.handler);
    FlowExits exits = {0};
    flow_sequence(a, entry, body, &exits);
    Binding *inner = meo_context->locals;
    for (int i = 0; i < FLOW_EXIT_COUNT; ++i) {
        ProofPath *p = exits.path[i];
        if (!p) continue;
        meo_context->locals = inner;
        meo_context->current_flow = p->state;
        flow_pop_locals(outer.locals);
        p->state = meo_context->current_flow;
        if (out->path[i]) flow_join(a, &out->path[i], p);
        else out->path[i] = p;
    }
    for (FlowJump *j = exits.jumps; j; j = j->next) {
        ProofPath *p = j->path;
        meo_context->locals = inner;
        meo_context->current_flow = p->state;
        flow_pop_locals(outer.locals);
        p->state = meo_context->current_flow;
        flow_jump(a, out, j->target, j->route, p);
    }
    restore_scope(outer);
}

/* Analyze a pending exception through cleanup without letting a
   secondary failure replace its type. Cancellation and fatal unwinding
   use the same cleanup but never feed a catch or ordinary continuation. */
static void unwind_pending(FlowAnalysis *a, ProofPath input, Statement *body,
                           Type primary, FlowPath *errors) {
    ProofContext *ctx = a->context;
    Region *outer = ctx->region;
    Region cleanup = {meo_context->locals, NULL, input};
    ctx->region = &cleanup;
    FlowExits exits = {0};
    flow_block(a, &input, body, &exits);
    ctx->region = outer;
    if (outer) {
        ProofPath interrupted_path = region_path(outer, cleanup.checkpoint);
        merge_proofs(&outer->checkpoint, &interrupted_path, sizeof(input));
    }
    if (!errors) return;
    ProofPath *normal = exits.path[FLOW_NORMAL];
    if (normal) failure(a, *normal, errors, primary);
    for (Failure *f = cleanup.pending; f; f = f->next)
        failure(a, f->path, errors, primary);
}

static void protected_proofs(FlowAnalysis *a, FlowPath path, Statement *s,
                             FlowExits *exits, FlowPath *errors) {
    ProofContext *ctx = a->context;
    Region *outer = ctx->region;
    Region region = {meo_context->locals, NULL, *(ProofPath *)path};
    ctx->region = &region;
    flow_block(a, path, s->body, exits);

    /* Handler failures escape to the enclosing try, never a sibling. */
    Failure *pending = region.pending;
    region.pending = NULL;
    for (CatchClause *c = s->catches; c; c = c->next) {
        Type type = c->catch_all ? INVALID : intern_struct(c->type_name)->type;
        Failure *remaining = pending;
        FlowPath matched = NULL;
        for (Failure **link = &pending; *link;) {
            Failure *f = *link;
            if (c->catch_all || !f->type || f->type == type)
                flow_join(a, &matched, &f->path);
            if (c->catch_all || (f->type && f->type == type))
                *link = f->next;
            else
                link = &f->next;
        }
        if (!matched) continue;
        if (s == ctx->root) {
            HandlerEntry *h = allocate(sizeof(*h));
            *h = (HandlerEntry){c, ((ProofPath *)matched)->state, ctx->plan->handlers};
            ctx->plan->handlers = h;
        }
        Failure *saved = ctx->caught;
        Failure typed = {.type = type};
        ctx->caught = c->catch_all ? remaining : &typed;
        proof_scope(a, matched, c->body, exits, (FlowScope){.handler = c});
        ctx->caught = saved;
    }
    ctx->region = outer;
    if (s == ctx->root) ctx->plan->cleanup = region.checkpoint.state;
    if (outer) {
        if (s->finally_body) {
            unwind_pending(a, region.checkpoint, s->finally_body, INVALID, NULL);
        } else {
            ProofPath interrupted = region_path(outer, region.checkpoint);
            merge_proofs(&outer->checkpoint, &interrupted, sizeof(interrupted));
        }
    }
    Failure *groups[] = {pending, region.pending};
    for (int k = 0; k < 2; ++k) {
        for (Failure *f = groups[k]; f; f = f->next) {
            if (s->finally_body && outer)
                unwind_pending(a, f->path, s->finally_body, f->type, errors);
            else
                failure(a, f->path, errors, f->type);
        }
    }
}

/* Only a direct local still denotes the tested snapshot. */
static Outcome arm_outcome(Expression *subject, SwitchArm *arms, SwitchPattern *pattern,
                           FlowState entry, Type type) {
    meo_context->current_flow = entry;
    Binding *b = subject->kind == VARIABLE ? find_local(subject->token.text) : NULL;
    int fallback = !pattern || pattern->kind == SWITCH_DEFAULT;
    int yes = 0, no = 0, absent = 0;
    if (fallback) {
        for (SwitchArm *arm = arms; arm; arm = arm->next) {
            SwitchPattern *p = arm->pattern;
            absent |= p->kind == SWITCH_NULL;
            int value = p->constant ? boolean_literal(p->constant) : 0;
            yes |= value > 0;
            no |= value < 0;
        }
        if (!type && b) type = b->type;
        StructType *record = type ? struct_for_type(base_value_type(type)) : NULL;
        if (!pattern && record && record->enum_type) return (Outcome){entry, 1};
        if (yes && no && (absent || type == BOOL || flow_present(b)))
            return (Outcome){entry, 1};
    }
    Binding *received = received_test(subject, pattern ? pattern->constant : NULL);
    if (received && received->id) prove_present(received);
    if (b && has_nullable_storage(b->type)) {
        if (fallback ? absent : pattern->kind != SWITCH_NULL) prove_present(b);
        else if (!fallback && flow_present(b)) return (Outcome){entry, 1};
    }
    if (!fallback && pattern->kind == SWITCH_TYPE && b && b->type == WEAK &&
        b->class_type && !b->list_type) {
        Class *matched = require_class(pattern->type_name);
        if (conflicts(flow_read(b), matched)) return (Outcome){entry, 1};
        refine(b, matched);
    }
    int truth = fallback ? no - yes : pattern->constant ? boolean_literal(pattern->constant) : 0;
    if (truth) {
        Outcomes test = split(subject, (Outcome){meo_context->current_flow, 0});
        return truth > 0 ? test.yes : test.no;
    }
    return (Outcome){meo_context->current_flow, 0};
}

/* Arms are alternatives. A call in one arm cannot invalidate the
   receiver in its siblings, but can invalidate it after the expression. */
FlowArms flow_begin_arms(Expression *subject, SwitchArm *arms) {
    return (FlowArms){subject, arms, meo_context->locals, meo_context->current_flow, meo_context->current_this_live, meo_context->current_this_live};
}

void flow_enter_arm(FlowArms *scope, SwitchPattern *pattern) {
    meo_context->current_this_live = scope->live;
    meo_context->current_flow = arm_outcome(scope->subject, scope->arms, pattern, scope->entry, INVALID).state;
    bind_switch_pattern(pattern);
}

/* A conditional break can lose the receiver even when the path that
   continues within the arm is safe. Carry that fact with the break. */
#define UNPROVEN_BREAK FLOW_ROUTE(FLOW_EXIT_COUNT)

void flow_leave_arm(FlowArms *scope, FlowRoutes routes) {
    if ((routes & UNPROVEN_BREAK) || ((routes & FLOW_NEXT) && !meo_context->current_this_live))
        scope->all_live = 0;
    meo_context->current_this_live = scope->all_live;
    /* Restore the whole snapshot, keeping function-wide duplicate checks. */
    meo_context->locals = scope->outer;
    meo_context->current_flow = scope->entry;
}

static FlowPath arm_proofs(FlowAnalysis *a, FlowPath path, Expression *subject,
                           SwitchArm *arms, SwitchPattern *pattern) {
    ProofPath *p = path;
    meo_context->current_flow = p->state;
    Type type = pattern ? INVALID : flow_expression_type(subject);
    Outcome arm = arm_outcome(subject, arms, pattern, p->state, type);
    if (arm.impossible) return NULL;
    ProofPath *result = flow_copy(a, p);
    result->state = arm.state;
    return result;
}

FlowPlan flow_plan_control(Statement *stmt) {
    ProofPath header = {meo_context->current_flow, meo_context->current_flow, stmt->kind == TRY && meo_context->current_this_live};
    FlowPlan plan = {0};
    ProofContext context = {.root = stmt, .plan = &plan};
    FlowAnalysis analysis = {
        .context = &context, .protect = protected_proofs, .raise = raise_proofs,
        .width = sizeof(header), .merge = merge_proofs, .condition = test_proofs,
        .expression = expression_proofs, .statement = statement_proofs,
        .arm = arm_proofs, .scope = proof_scope, .iteration_failure = iteration_failure
    };
    FlowExits exits = {0};
    ProofPath *after;
    if (stmt->kind == TRY) {
        after = flow_protected(&analysis, flow_copy(&analysis, &header), stmt, &exits);
        ProofPath *jump = exits.path[FLOW_BREAK];
        if (jump && !jump->receiver_live) plan.routes |= UNPROVEN_BREAK;
        plan.after_live = after && after->receiver_live;
        flow_invalidate_receiver();
    } else if (stmt->kind == SWITCH) {
        after = flow_switch(&analysis, &header, stmt->value, stmt->switch_arms,
                            &exits.path[FLOW_THROW], &exits);
    } else {
        after = flow_loop(&analysis, &header, stmt, &exits);
    }
    plan.body = header.state;
    plan.after = after ? after->state : header.entry;
    if (after) plan.routes |= FLOW_NEXT;
    for (int i = 0; i < FLOW_EXIT_COUNT; ++i)
        if (i != FLOW_NORMAL && exits.path[i]) plan.routes |= FLOW_ROUTE(i);
    if (stmt->kind == WHILE) {
        plan.body = split(stmt->value, (Outcome){header.state, 0}).yes.state;
        meo_context->current_flow = header.state;
        flow_invalidate_receiver();
    } else {
        meo_context->current_flow = header.entry;
    }
    return plan;
}

FlowRoutes flow_finish_switch(FlowPlan plan) {
    meo_context->current_flow = plan.after;
    meo_context->current_this_live = meo_context->current_this_live && (plan.routes & FLOW_NEXT);
    return plan.routes;
}

FlowRoutes flow_finish_control(FlowPlan plan) {
    meo_context->current_flow = plan.after;
    meo_context->current_this_live = plan.after_live;
    return plan.routes;
}

FlowState flow_begin_rhs(Expression *e) {
    FlowState saved = meo_context->current_flow;
    Outcomes left = split(e->left, (Outcome){saved, 0});
    meo_context->current_flow = equal(e->token.text, "&&") ? left.yes.state : left.no.state;
    return saved;
}

FlowState flow_snapshot(void) {
    return meo_context->current_flow;
}

void flow_restore(FlowState state) {
    meo_context->current_flow = state;
}

FlowBranch flow_begin_if(Expression *condition) {
    FlowBranch branch = {.entry = meo_context->current_flow};
    Outcomes t = split(condition, (Outcome){branch.entry, 0});
    meo_context->current_flow = t.yes.state;
    branch.alternative = t.no.state;
    branch.yes_impossible = t.yes.impossible;
    branch.no_impossible = t.no.impossible;
    branch.entry_live = meo_context->current_this_live;
    return branch;
}

void flow_begin_else(FlowBranch *branch) {
    branch->then_exit = meo_context->current_flow;
    branch->then_live = meo_context->current_this_live;
    meo_context->current_this_live = branch->entry_live;
    meo_context->current_flow = branch->alternative;
}

FlowRoutes flow_end_if(FlowBranch branch, FlowRoutes yes, FlowRoutes no) {
    if (branch.yes_impossible) yes = 0;
    if (branch.no_impossible) no = 0;
    Outcome a = {branch.then_exit, !(yes & FLOW_NEXT)};
    Outcome b = {meo_context->current_flow, !(no & FLOW_NEXT)};
    meo_context->current_flow = common((Outcome){branch.entry, 0}, a, b).state;
    meo_context->current_this_live = ((yes | no) & FLOW_NEXT) &&
                        (a.impossible || branch.then_live) && (b.impossible || meo_context->current_this_live);
    return yes | no;
}

/* Continue checking dead source, but never let it reopen a closed path. */
FlowRoutes flow_append(FlowRoutes before, StatementKind kind, FlowRoutes nested) {
    if (!(before & FLOW_NEXT)) return before;
    switch (kind) {
    case RETURN: nested = FLOW_ROUTE(FLOW_RETURN); break;
    case THROW: case RETHROW: nested = FLOW_ROUTE(FLOW_THROW); break;
    case BREAK:
        nested = FLOW_ROUTE(FLOW_BREAK);
        if (!meo_context->current_this_live) nested |= UNPROVEN_BREAK;
        break;
    case CONTINUE: nested = FLOW_ROUTE(FLOW_CONTINUE); break;
    default: break;
    }
    return (before & ~FLOW_NEXT) | nested;
}

/* Stop a local proof from following a declaration into a later
   lowering of the same source (for example an inlined finally). */
void flow_pop_locals(Binding *outer) {
    while (meo_context->locals != outer) {
        forget(meo_context->locals->id);
        meo_context->locals = meo_context->locals->next;
    }
}

/* Drop block-local proofs. A loop installs its converged exit separately. */
void flow_end_scope(FlowState entry) {
    FlowState exit = meo_context->current_flow;
    meo_context->current_flow = entry;
    for (const FlowEntry *e = exit.head; e != entry.head; e = e->previous)
        if (!e->read) forget(e->id);
}
