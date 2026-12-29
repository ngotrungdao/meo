#include "../sema/flow.h"

#include <string.h>

/* Facts describe possible states on normal completion. NULL is an
   unreachable edge. Runtime checks remain in the generated code. */
enum { OPEN = 1, CLOSED = 2, MOVED = 4, UNKNOWN = OPEN | CLOSED };
typedef unsigned char *State;
typedef struct Place {
    const char *owner, *field;
    Statement *declaration;
    unsigned index;
    struct Place *next;
} Place;
typedef struct Observer {
    Expression *site;
    const char *owner;
    struct Observer *next;
} Observer;
typedef struct Use {
    Expression *site;
    Place *place;
    unsigned states;
    int output;
    struct Use *next;
} Use;
/* A saved isOpen() or native result refines its owner only while both
   remain unchanged on every incoming path. */
enum { CURRENT = 1, INVALIDATED = 2 };
typedef struct Relation {
    Statement *result;
    Place *place;
    Binding *parameter;
    unsigned index;
    struct Relation *next;
} Relation;
typedef struct {
    ResourceTargets targets;
    Statement *body;
    Place *places;
    Observer *observers;
    Relation *relations;
    unsigned count;
    Use *uses;
} Flow;
/* A separate pass for each exposed field keeps the alias domain small.
   Bits are joined across branches, loop back edges and protected exits.
   No proof or handle escapes the compiler arena. */
enum { OTHER = 1, TARGET = 2 };
typedef struct Slot {
    const char *name;
    unsigned index;
    Function *callable;
    struct Slot *next;
} Slot;
typedef struct Summary {
    Function *function;
    const char *input;
    struct Summary *next;
} Summary;
typedef struct {
    ResourceTargets targets;
    Statement *owner;
    const char *field;
    Summary *calls;
    Observer *reads;
    int uncertain;
} Proof;
typedef struct {
    Proof *proof;
    Slot *slots;
    unsigned width;
    int root;
} Aliases;

static int merge_resources(void *, const void *, size_t);

static Slot *slot(Aliases *a, const char *name) {
    for (Slot *p = a->slots; p; p = p->next)
        if (equal(p->name, name)) return p;
    return NULL;
}

static Slot *add_slot(Aliases *a, const char *name) {
    Slot *p = allocate(sizeof(*p));
    *p = (Slot){name, a->width++, NULL, a->slots};
    return a->slots = p;
}

/* Names are unique within one function. Only immutable local callable
   bindings have a known indirect target, even on a later loop pass. */
static void slots(Aliases *a, Statement *s) {
    for (; s; s = s->next) {
        if (s->kind == OBSERVE) add_slot(a, s->token.text);
        if (s->kind == DECLARE && s->value) {
            Function *fn = s->value->callable_target;
            if (s->value->kind == LAMBDA) fn = s->value->lambda;
            if (fn) add_slot(a, s->token.text)->callable = fn;
        }
        if (s->kind == ASSIGN && s->destination->kind == VARIABLE) {
            Slot *p = slot(a, s->destination->token.text);
            if (p) p->callable = NULL;
        }
        slots(a, s->body);
        slots(a, s->alternative);
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next) slots(a, arm->body);
        for (CatchClause *c = s->catches; c; c = c->next) slots(a, c->body);
        slots(a, s->finally_body);
    }
}

static int enqueue_summary(void *context, Function *fn, const char *input) {
    Proof *proof = context;
    if (!fn || fn->external || fn->abstract_method || fn->generic_template ||
        fn->task_body || fn->isolate_body || !fn->body) return 0;
    for (Summary *p = proof->calls; p; p = p->next)
        if (p->function == fn && equal(p->input, input)) return 1;
    Summary *p = allocate(sizeof(*p));
    *p = (Summary){fn, input, proof->calls};
    proof->calls = p;
    return 1;
}

static unsigned target(Aliases *a, State state, Expression *e) {
    Slot *p = e && e->kind == VARIABLE ? slot(a, e->token.text) : NULL;
    return p ? state[p->index] : OTHER;
}

static int resource_field(Proof *proof, Expression *e) {
    if (!e || e->kind != FIELD) return 0;
    for (Class *t = proof->owner->resource_class; t; t = t->base)
        for (Binding *b = t->fields; b; b = b->next)
            if (equal(b->name, e->token.text)) return b->native_resource_contract.text != NULL;
    return 0;
}

static void alias_value(Aliases *a, State state, Expression *e) {
    if (!e || a->proof->uncertain) return;
    Proof *proof = a->proof;
    if (e->kind == LAMBDA) {
        if (!e->lambda) { proof->uncertain = 1; return; }
        for (Binding *b = e->lambda->captures; b; b = b->next) {
            Slot *p = slot(a, b->name);
            if (p && (state[p->index] & TARGET) && !enqueue_summary(proof, e->lambda, b->name))
                proof->uncertain = 1;
        }
        return;
    }
    if (e->kind == VARIABLE) {
        if (target(a, state, e) & TARGET) proof->uncertain = 1;
        return;
    }
    if (e->kind == BINARY && (equal(e->token.text, "==") || equal(e->token.text, "!=")) &&
        ((e->left->kind == VARIABLE && is_null_literal(e->right)) ||
         (e->right->kind == VARIABLE && is_null_literal(e->left)))) return;
    if (e->kind == METHOD && !e->arguments && equal(e->token.text, "isOpen") &&
        resource_field(proof, e->left) && e->left->weak_access &&
        equal(e->left->token.text, proof->field) && e->left->left->kind == VARIABLE) {
        if (a->root) {
            Observer *r = proof->reads;
            while (r && r->site != e->left) r = r->next;
            if (!r) {
                r = allocate(sizeof(*r));
                *r = (Observer){e->left, proof->owner->token.text, proof->reads};
                proof->reads = r;
            }
            if (target(a, state, e->left->left) != TARGET) r->owner = NULL;
        }
        return;
    }
    if (resource_field(proof, e) && (target(a, state, e->left) & TARGET)) {
        /* Direct stores on the owner are modeled by the resource pass. */
        if (!a->root || e->weak_access)
            proof->uncertain |= equal(e->token.text, proof->field);
        return;
    }
    if (e->kind == METHOD && (target(a, state, e->left) & TARGET)) {
        if (!proof->targets(e, NULL, NULL, enqueue_summary, proof)) proof->uncertain = 1;
    } else alias_value(a, state, e->left);
    alias_value(a, state, e->right);
    for (Expression *arg = e->arguments; arg; arg = arg->next) {
        if (target(a, state, arg) & TARGET) {
            Slot *callee = e->kind == CALL && e->left && e->left->kind == VARIABLE ?
                           slot(a, e->left->token.text) : NULL;
            if (!proof->targets(e, arg, callee ? callee->callable : NULL,
                                         enqueue_summary, proof)) proof->uncertain = 1;
        } else alias_value(a, state, arg);
    }
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
        alias_value(a, state, arm->pattern->constant);
        alias_value(a, state, arm->result);
    }
}

static FlowPath alias_expression(FlowAnalysis *a, FlowPath s, Expression *e, FlowPath *errors) {
    alias_value(a->context, s, e);
    flow_join(a, errors, s);
    return s;
}

static FlowTest alias_condition(FlowAnalysis *a, FlowPath s, Expression *e, FlowPath *errors) {
    alias_expression(a, s, e, errors);
    return (FlowTest){flow_copy(a, s), s};
}

static FlowPath alias_statement(FlowAnalysis *a, FlowPath s, Statement *stmt, FlowPath *errors) {
    Aliases *env = a->context;
    Expression *e = stmt->value;
    flow_join(a, errors, s);
    Slot *dest = stmt->kind == OBSERVE ? slot(env, stmt->token.text) :
                 stmt->kind == ASSIGN && stmt->destination->kind == VARIABLE ?
                 slot(env, stmt->destination->token.text) : NULL;
    if (env->root && stmt == env->proof->owner) ((State)s)[0] = TARGET;
    if (dest) {
        unsigned next = target(env, s, e);
        if (e && e->kind != VARIABLE) alias_value(env, s, e);
        State state = s;
        if (stmt->assign_if_absent) next |= state[dest->index];
        state[dest->index] = next;
    } else {
        alias_value(env, s, stmt->destination);
        alias_value(env, s, e);
    }
    return s;
}

static void alias_scope(FlowAnalysis *a, FlowPath s, Statement *body, FlowExits *out, FlowScope scope) {
    Aliases *env = a->context;
    if (scope.pattern) alias_value(env, s, scope.pattern->constant);
    FlowExits inner = {0};
    flow_sequence(a, s, body, &inner);
    int expires = 0;
    if (env->root)
        for (Statement *p = body; p; p = p->next)
            if (p == env->proof->owner) expires = 1;
    for (int i = 0; i < FLOW_EXIT_COUNT; ++i) {
        if (expires && inner.path[i]) memset(inner.path[i], OTHER, env->width);
        flow_join(a, &out->path[i], inner.path[i]);
    }
    for (FlowJump *j = inner.jumps; j; j = j->next) {
        if (expires) memset(j->path, OTHER, env->width);
        flow_jump(a, out, j->target, j->route, j->path);
    }
}

static void analyze_aliases(Proof *proof, Statement *body, Summary *call) {
    Aliases env = {.proof = proof, .root = !call};
    Slot *input = add_slot(&env, call ? call->input : proof->owner->token.text);
    if (call)
        for (Binding *p = call->function->parameters; p; p = p->next)
            if (p->type == WEAK && !equal(p->name, call->input)) add_slot(&env, p->name);
    slots(&env, body);
    State entry = allocate(env.width);
    memset(entry, OTHER, env.width);
    if (call) entry[input->index] = TARGET;
    FlowAnalysis analysis = {
        .context = &env, .width = env.width, .merge = merge_resources,
        .condition = alias_condition, .expression = alias_expression,
        .statement = alias_statement, .scope = alias_scope
    };
    FlowExits out = {0};
    flow_block(&analysis, entry, body, &out);
}

static int stable_field(Flow *f, Statement *owner, const char *field) {
    Proof proof = {.targets = f->targets, .owner = owner, .field = field};
    analyze_aliases(&proof, f->body, NULL);
    /* Validate the whole recursive group before publishing any fact. */
    Summary *checked = NULL;
    while (!proof.uncertain && proof.calls != checked) {
        Summary *batch = proof.calls;
        for (Summary *p = batch; p != checked; p = p->next)
            analyze_aliases(&proof, p->function->body, p);
        checked = batch;
    }
    if (proof.uncertain) return 0;
    while (proof.reads) {
        Observer *r = proof.reads;
        proof.reads = r->next;
        if (!r->owner) continue;
        r->next = f->observers;
        f->observers = r;
    }
    return 1;
}

static void add_place(Flow *f, Statement *s, const char *field) {
    Place *p = allocate(sizeof(*p));
    *p = (Place){s ? s->token.text : "this", field, s, f->count++, f->places};
    f->places = p;
}

static void fields(Flow *f, Statement *s, Class *type) {
    for (; type; type = type->base)
        for (Binding *b = type->fields; b; b = b->next)
            if (b->native_resource_contract.text && (!s || !s->owner_exposed || stable_field(f, s, b->name)))
                add_place(f, s, b->name);
}

static Place *place(Flow *f, Expression *e) {
    if (!e) return NULL;
    const char *field = NULL, *owner = NULL;
    if (e->kind == FIELD) {
        field = e->token.text;
        if (e->weak_access) {
            for (Observer *w = f->observers; w; w = w->next)
                if (e == w->site) { owner = w->owner; break; }
            if (!owner) return NULL;
        }
        e = e->left;
    }
    if (!e || e->kind != VARIABLE) return NULL;
    if (!owner) owner = e->token.text;
    for (Place *p = f->places; p; p = p->next)
        if (equal(p->owner, owner) &&
            (field ? p->field && equal(p->field, field) : !p->field))
            return p;
    return NULL;
}

static void remember(Flow *f, Statement *stmt, Expression *owner, Binding *b) {
    Place *p = place(f, owner);
    if (!p) return;
    Relation *r = allocate(sizeof(*r));
    *r = (Relation){stmt, p, b, f->count++, f->relations};
    f->relations = r;
}

/* A field identity always includes its owner. */
static void collect(Flow *f, Statement *s) {
    for (; s; s = s->next) {
        if (s->kind == OWN && s->runtime_type == RT_NATIVE_RESOURCE)
            add_place(f, s, NULL);
        if (s->resource_class)
            fields(f, s, s->resource_class);
        Expression *e = s->value;
        if (s->kind == DECLARE && e) {
            if (e->kind == METHOD && equal(e->token.text, "isOpen"))
                remember(f, s, e->left, NULL);
            if (e->kind == CALL)
                for (Expression *a = e->arguments; a; a = a->next) {
                    Binding *b = a->resource_parameter;
                    if (b && (b->native_take_policy || b->native_owned_out_conditional))
                        remember(f, s, a->kind == TRANSFER ? a->left : a, b);
                }
        }
        collect(f, s->body);
        collect(f, s->alternative);
        for (SwitchArm *a = s->switch_arms; a; a = a->next) collect(f, a->body);
        for (CatchClause *c = s->catches; c; c = c->next) collect(f, c->body);
        collect(f, s->finally_body);
    }
}

static void forget_result(Flow *f, State s, Expression *e) {
    if (!s || !e || e->kind != VARIABLE) return;
    for (Relation *r = f->relations; r; r = r->next)
        if (equal(r->result->token.text, e->token.text)) s[r->index] = INVALIDATED;
}

/* Resource facts are sets of possible states, including moved handles. */
static int merge_resources(void *dest, const void *source, size_t width) {
    State to = dest;
    const unsigned char *from = source;
    int changed = 0;
    for (size_t i = 0; i < width; ++i) {
        unsigned old = to[i];
        to[i] |= from[i];
        changed |= old != to[i];
    }
    return changed;
}

/* A site can be visited from several loop iterations and finally exits.
   Diagnose only after all incoming states have been combined. */
static void check(Flow *f, State s, Expression *e, int output) {
    Place *p = place(f, e);
    if (!p || !s) return;
    Use *u = f->uses;
    while (u && u->site != e) u = u->next;
    if (!u) {
        u = allocate(sizeof(*u));
        *u = (Use){e, p, 0, output, f->uses};
        f->uses = u;
    }
    u->states |= s[p->index];
}

static void set(Flow *f, State s, Expression *e, unsigned state) {
    Place *p = place(f, e);
    if (!p || !s) return;
    s[p->index] = state;
    for (Relation *r = f->relations; r; r = r->next)
        if (r->place == p) s[r->index] = INVALIDATED;
}

static FlowPath expression(FlowAnalysis *, FlowPath, Expression *, FlowPath *);

/* Match a direct native result test against the declared raw predicate.
   Unmatched comparisons and discarded results retain both outcomes. */
static int matches(Binding *b, Expression *literal) {
    int policy = b->native_owned_out ? b->native_owned_out_policy : b->native_take_policy;
    if (!literal) return policy == 1 ? 1 : policy == 2 ? -1 : 0;
    int negative = literal->kind == NEGATE && equal(literal->token.text, "-");
    if (negative) literal = literal->left;
    if (!literal || literal->kind != LITERAL) return 0;
    const char *v = literal->token.text;
    if (policy == 4 || policy == 5)
        return equal(v, "null") ? (policy == 4 ? 1 : -1) : 0;
    if (policy == 6 || policy == 7)
        return equal(v, "0") ? (policy == 6 ? 1 : -1) : 0;
    if ((policy == 8 || policy == 9) && literal->token.kind == NUMBER &&
        negative == b->native_take_negative) {
        uint64_t n = 0;
        for (; *v; ++v) {
            if (*v < '0' || *v > '9' || n > (UINT64_MAX - (*v - '0')) / 10) return 0;
            n = n * 10 + (*v - '0');
        }
        if (n == b->native_take_magnitude) return policy == 8 ? 1 : -1;
    }
    return 0;
}

static FlowTest call(FlowAnalysis *a, State s, Expression *e, Expression *literal, FlowPath *errors) {
    Flow *f = a->context;
    /* All argument expressions run before native borrow/transfer checks. */
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (!arg->resource_parameter || arg->kind != TRANSFER)
            s = expression(a, s, arg, errors);
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (arg->resource_parameter && arg->resource_parameter->native_pointer == 2)
            forget_result(f, s, arg);
    flow_join(a, errors, s);
    /* Check each input against the same pre-call snapshot. Runtime alias
       checks precede any mutation even for two spellings of one field. */
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (arg->resource_parameter)
            check(f, s, arg->kind == TRANSFER ? arg->left : arg, arg->resource_parameter->native_owned_out);
    FlowTest out = {s, flow_copy(a, s)};
    for (Expression *arg = e->arguments; arg; arg = arg->next) {
        Binding *b = arg->resource_parameter;
        if (!b) continue;
        Expression *owner = arg->kind == TRANSFER ? arg->left : arg;
        unsigned yes = OPEN, no = OPEN;
        int match = matches(b, literal);
        if (b->native_owned_out) {
            yes = b->native_owned_out_conditional && match < 0 ? CLOSED : UNKNOWN;
            no = b->native_owned_out_conditional && match > 0 ? CLOSED : UNKNOWN;
        } else if (b->native_take_policy) {
            if (b->native_take_policy == 3) yes = no = MOVED;
            else if (!match) yes = no = OPEN | MOVED;
            else {
                yes = match > 0 ? MOVED : OPEN;
                no = match < 0 ? MOVED : OPEN;
            }
        }
        set(f, out.yes, owner, yes);
        set(f, out.no, owner, no);
    }
    return out;
}

static FlowTest saved_result(FlowAnalysis *a, State s, Expression *e, Expression *literal) {
    Flow *f = a->context;
    FlowTest t = {s, flow_copy(a, s)};
    for (Relation *r = f->relations; r; r = r->next) {
        if (s[r->index] != CURRENT || !equal(r->result->token.text, e->token.text)) continue;
        int match = r->parameter ? matches(r->parameter, literal) : 1;
        if (!match) continue;
        unsigned yes = OPEN, no = CLOSED | MOVED;
        if (r->parameter && r->parameter->native_owned_out) { yes = UNKNOWN; no = CLOSED; }
        else if (r->parameter) { yes = MOVED; no = OPEN; }
        unsigned i = r->place->index;
        if (t.yes && !(((State)t.yes)[i] &= match > 0 ? yes : no)) t.yes = NULL;
        if (t.no && !(((State)t.no)[i] &= match > 0 ? no : yes)) t.no = NULL;
    }
    return t;
}

static FlowTest condition(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    Flow *f = a->context;
    State s = path;
    if (!s) return (FlowTest){0};
    const char *op = e->token.text;
    if (e->kind == LITERAL && equal(op, "true")) return (FlowTest){s, NULL};
    if (e->kind == LITERAL && equal(op, "false")) return (FlowTest){NULL, s};
    if (e->kind == METHOD && equal(op, "isOpen")) {
        Place *p = place(f, e->left);
        if (p) {
            unsigned state = s[p->index];
            FlowTest t = {state & OPEN ? flow_copy(a, s) : NULL, state & (CLOSED | MOVED) ? s : NULL};
            if (t.yes) ((State)t.yes)[p->index] = OPEN;
            if (t.no) ((State)t.no)[p->index] &= ~OPEN;
            return t;
        }
    }
    if (e->kind == CALL) return call(a, s, e, NULL, errors);
    if (e->kind == VARIABLE) return saved_result(a, s, e, NULL);
    int invert;
    Expression *operand = boolean_operand(e, &invert);
    if (operand) {
        FlowTest t = condition(a, s, operand, errors);
        return invert ? (FlowTest){t.no, t.yes} : t;
    }
    if (short_circuit(e)) {
        FlowTest left = condition(a, s, e->left, errors);
        int both = equal(op, "&&");
        FlowTest right = condition(a, both ? left.yes : left.no, e->right, errors);
        if (both) flow_join(a, &right.no, left.no);
        else flow_join(a, &right.yes, left.yes);
        return right;
    }
    if (e->kind == BINARY && (equal(op, "==") || equal(op, "!="))) {
        Expression *x = e->left, *v = e->right;
        if (x->kind == LITERAL || (x->kind == NEGATE && x->left->kind == LITERAL)) {
            x = e->right;
            v = e->left;
        }
        invert = equal(op, "!=");
        FlowTest t;
        if ((x->kind == CALL || x->kind == VARIABLE) && (v->kind == LITERAL ||
                   (v->kind == NEGATE && v->left->kind == LITERAL))) {
            t = x->kind == CALL ? call(a, s, x, v, errors) : saved_result(a, s, x, v);
        } else goto unknown;
        return invert ? (FlowTest){t.no, t.yes} : t;
    }
unknown:
    s = expression(a, s, e, errors);
    return (FlowTest){s, flow_copy(a, s)};
}

static FlowPath expression(FlowAnalysis *a, FlowPath s, Expression *e, FlowPath *errors) {
    Flow *f = a->context;
    if (!s || !e || e->kind == LAMBDA) return s;
    if (e->kind == CALL || short_circuit(e)) {
        FlowTest t = condition(a, s, e, errors);
        flow_join(a, &t.yes, t.no);
        return t.yes;
    }
    if (e->kind == SWITCH_EXPRESSION)
        return flow_switch(a, s, e->left, e->switch_arms, errors, NULL);
    s = expression(a, s, e->left, errors);
    if (e->kind == TRANSFER) {
        check(f, s, e->left, 0);
        set(f, s, e->left, MOVED);
        return s;
    }
    if (e->kind == BINARY && equal(e->token.text, "??")) {
        FlowPath fallback = expression(a, flow_copy(a, s), e->right, errors);
        flow_join(a, e->coalesce_throw_line ? errors : &s, fallback);
        return s;
    }
    s = expression(a, s, e->right, errors);
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        s = expression(a, s, arg, errors);
    if (e->kind == METHOD)
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            if (arg->resource_parameter) check(f, s, arg, 0);
    if (e->kind == METHOD && place(f, e->left)) {
        if (equal(e->token.text, "close")) set(f, s, e->left, CLOSED);
        else if (e->conversion == NATIVE_BOUNDED_COPY) {
            /* A closed copy raises a catchable NativeStringError. */
            flow_join(a, errors, s);
            set(f, s, e->left, OPEN);
        }
    } else if (e->kind == METHOD || e->kind == AWAIT || e->kind == INDEX ||
               e->kind == BINARY || e->kind == CAST) {
        flow_join(a, errors, s);
    }
    return s;
}

static FlowPath resource_statement(FlowAnalysis *a, FlowPath s, Statement *stmt, FlowPath *errors) {
    Flow *f = a->context;
    Expression *e = stmt->value;
    switch (stmt->kind) {
    case OWN: {
        /* Allocation of a replacement wrapper precedes a move. */
        flow_join(a, errors, s);
        s = expression(a, s, e, errors);
        Expression *arg = e ? e->arguments : NULL;
        if (stmt->runtime_type == RT_NATIVE_VIEW) check(f, s, arg, 0);
        for (Place *p = f->places; p && s; p = p->next) {
            if (p->declaration != stmt) continue;
            if (p->field) ((State)s)[p->index] = stmt->local_class ? CLOSED : UNKNOWN;
            else ((State)s)[p->index] = arg && is_null_literal(arg) ? CLOSED :
                               arg && arg->kind == TRANSFER && !arg->left->weak_access ? OPEN : UNKNOWN;
        }
        break;
    }
    case DECLARE:
        s = expression(a, s, e, errors);
        for (Relation *r = f->relations; s && r; r = r->next)
            if (r->result == stmt) ((State)s)[r->index] = CURRENT;
        break;
    case ASSIGN: {
        State skipped = (stmt->assign_if_absent || stmt->destination->weak_access ||
            (e && e->kind == TRANSFER && e->left->kind == METHOD && e->left->weak_access))
            ? flow_copy(a, s) : NULL;
        forget_result(f, s, stmt->destination);
        s = expression(a, s, stmt->destination, errors);
        /* Receiver evaluation and result staging can fail before commit. */
        if (stmt->destination->kind == FIELD ||
            (e && e->kind == TRANSFER && e->left->kind != VARIABLE))
            flow_join(a, errors, s);
        s = expression(a, s, e, errors);
        if (e && e->kind == NEW_OBJECT && e->runtime_type == RT_NATIVE_RESOURCE) {
            /* Arguments can change the destination. A null factory result
               leaves the original slot closed, even on normal return. */
            check(f, s, stmt->destination, 1);
            set(f, s, stmt->destination, UNKNOWN);
        } else {
            set(f, s, stmt->destination, OPEN);
        }
        flow_join(a, &s, skipped);
        break;
    }
    default:
        s = expression(a, s, e, errors);
        break;
    }
    return s;
}

void check_resource_flow(Function *function, Statement *body, ResourceTargets targets) {
    Flow f = {.body = body, .targets = targets};
    for (Binding *b = function->parameters; b; b = b->next) {
        if (!b->resource_mode) continue;
        add_place(&f, NULL, NULL);
        f.places->owner = b->name;
    }
    if (class_initializer(function))
        fields(&f, NULL, function->owner);
    collect(&f, body);
    if (!f.count) return;
    State entry = allocate(f.count);
    memset(entry, UNKNOWN, f.count);
    for (Relation *r = f.relations; r; r = r->next) entry[r->index] = INVALIDATED;
    for (Place *p = f.places; p; p = p->next)
        if (!p->declaration && p->field && !function->owner->base) entry[p->index] = CLOSED;
    FlowAnalysis analysis = {
        .context = &f, .width = f.count, .merge = merge_resources,
        .condition = condition, .expression = expression, .statement = resource_statement
    };
    FlowExits out = {0};
    flow_block(&analysis, entry, body, &out);
    Use *bad = NULL;
    for (Use *u = f.uses; u; u = u->next) {
        if (u->output ? u->states != OPEN : (u->states & OPEN) != 0) continue;
        if (!bad || u->site->token.line < bad->site->token.line) bad = u;
    }
    if (!bad) return;
    Place *p = bad->place;
    locate(bad->site->token);
    fail("NativeResource '%s%s%s' %s", p->owner, p->field ? "." : "", p->field ? p->field : "",
         bad->output ? "is already open. Close it before acquiring another handle" :
         bad->states == MOVED ? "was transferred and is closed" : "is closed");
}
