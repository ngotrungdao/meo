#include "emit_c_statements.h"
#include "emit_c_values.h"
#include "sema/flow.h"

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
    Place *places;
    Relation *relations;
    unsigned count;
    Use *uses;
} Flow;
static void add_place(Flow *f, Statement *s, const char *field) {
    Place *p = allocate(sizeof(*p));
    *p = (Place){s ? s->token.text : "this", field, s, f->count++, f->places};
    f->places = p;
}

static void fields(Flow *f, Statement *s, Class *type) {
    for (; type; type = type->base)
        for (Binding *b = type->fields; b; b = b->next)
            if (b->native_resource_contract.text)
                add_place(f, s, b->name);
}

static Place *place(Flow *f, Expression *e) {
    if (!e) return NULL;
    const char *field = NULL;
    if (e->kind == FIELD && !e->weak_access) {
        field = e->token.text;
        e = e->left;
    }
    if (!e || e->kind != VARIABLE) return NULL;
    for (Place *p = f->places; p; p = p->next)
        if (equal(p->owner, e->token.text) &&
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

/* Local names are unique within a function. Only track fields of distinct
   owners whose references have not escaped. Never key by field name alone. */
static void collect(Flow *f, Statement *s) {
    for (; s; s = s->next) {
        if (s->kind == OWN && s->runtime_type == RT_NATIVE_RESOURCE)
            add_place(f, s, NULL);
        if (s->resource_class && !s->owner_exposed)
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
        else if (equal(e->token.text, "copyUtf8Z")) {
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
            else ((State)s)[p->index] = arg && emit_c_is_null(arg) ? CLOSED :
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
        set(f, s, stmt->destination, OPEN);
        flow_join(a, &s, skipped);
        break;
    }
    default:
        s = expression(a, s, e, errors);
        break;
    }
    return s;
}

void emit_c_check_resource_flow(Function *function, Statement *body) {
    Flow f = {0};
    for (Binding *b = function->parameters; b; b = b->next) {
        if (!b->resource_mode) continue;
        add_place(&f, NULL, NULL);
        f.places->owner = b->name;
    }
    if (function->owner && function == function->owner->constructor)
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
         bad->output ? "is already open; owned output requires a closed resource" :
         bad->states == MOVED ? "was transferred and is closed" : "is closed");
}
