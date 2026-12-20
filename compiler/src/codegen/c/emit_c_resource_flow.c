#include "emit_c_statements.h"
#include "emit_c_values.h"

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
enum { NORMAL, BREAKING, CONTINUING, RETURNING, THROWING, EXIT_COUNT };
typedef struct { State path[EXIT_COUNT]; } Exits;
typedef struct { State yes, no; } Test;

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
        if (s->kind == OWN && s->list_type == LIST_NATIVE_RESOURCE)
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

static State copy(Flow *f, State s) {
    return s ? memcpy(allocate(f->count), s, f->count) : NULL;
}

static int join(Flow *f, State *to, State from) {
    if (!from) return 0;
    if (!*to) {
        *to = copy(f, from);
        return 1;
    }
    int changed = 0;
    for (unsigned i = 0; i < f->count; ++i) {
        unsigned old = (*to)[i];
        (*to)[i] |= from[i];
        changed |= old != (*to)[i];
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

static State expression(Flow *, State, Expression *, State *);
static Test condition(Flow *, State, Expression *, State *);
static void block(Flow *, State, Statement *, Exits *);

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

static Test call(Flow *f, State s, Expression *e, Expression *literal, State *errors) {
    /* All argument expressions run before native borrow/transfer checks. */
    for (Expression *a = e->arguments; a; a = a->next)
        if (!a->resource_parameter || a->kind != TRANSFER)
            s = expression(f, s, a, errors);
    for (Expression *a = e->arguments; a; a = a->next)
        if (a->resource_parameter && a->resource_parameter->native_pointer == 2)
            forget_result(f, s, a);
    join(f, errors, s);
    /* Check each input against the same pre-call snapshot. Runtime alias
       checks precede any mutation even for two spellings of one field. */
    for (Expression *a = e->arguments; a; a = a->next)
        if (a->resource_parameter)
            check(f, s, a->kind == TRANSFER ? a->left : a, a->resource_parameter->native_owned_out);
    Test out = {s, copy(f, s)};
    for (Expression *a = e->arguments; a; a = a->next) {
        Binding *b = a->resource_parameter;
        if (!b) continue;
        Expression *owner = a->kind == TRANSFER ? a->left : a;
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

static Test saved_result(Flow *f, State s, Expression *e, Expression *literal) {
    Test t = {s, copy(f, s)};
    for (Relation *r = f->relations; r; r = r->next) {
        if (s[r->index] != CURRENT || !equal(r->result->token.text, e->token.text)) continue;
        int match = r->parameter ? matches(r->parameter, literal) : 1;
        if (!match) continue;
        unsigned yes = OPEN, no = CLOSED | MOVED;
        if (r->parameter && r->parameter->native_owned_out) { yes = UNKNOWN; no = CLOSED; }
        else if (r->parameter) { yes = MOVED; no = OPEN; }
        unsigned i = r->place->index;
        if (t.yes && !(t.yes[i] &= match > 0 ? yes : no)) t.yes = NULL;
        if (t.no && !(t.no[i] &= match > 0 ? no : yes)) t.no = NULL;
    }
    return t;
}

static Test condition(Flow *f, State s, Expression *e, State *errors) {
    if (!s) return (Test){0};
    const char *op = e->token.text;
    if (e->kind == LITERAL && equal(op, "true")) return (Test){s, NULL};
    if (e->kind == LITERAL && equal(op, "false")) return (Test){NULL, s};
    if (e->kind == METHOD && equal(op, "isOpen")) {
        Place *p = place(f, e->left);
        if (p) {
            unsigned state = s[p->index];
            Test t = {state & OPEN ? copy(f, s) : NULL, state & (CLOSED | MOVED) ? s : NULL};
            if (t.yes) t.yes[p->index] = OPEN;
            if (t.no) t.no[p->index] &= ~OPEN;
            return t;
        }
    }
    if (e->kind == CALL) return call(f, s, e, NULL, errors);
    if (e->kind == VARIABLE) return saved_result(f, s, e, NULL);
    if (e->kind == BINARY && (equal(op, "&&") || equal(op, "||"))) {
        Test left = condition(f, s, e->left, errors);
        int both = equal(op, "&&");
        Test right = condition(f, both ? left.yes : left.no, e->right, errors);
        if (both) join(f, &right.no, left.no);
        else join(f, &right.yes, left.yes);
        return right;
    }
    if (e->kind == BINARY && (equal(op, "==") || equal(op, "!="))) {
        Expression *x = e->left, *v = e->right;
        if (x->kind == LITERAL || (x->kind == NEGATE && x->left->kind == LITERAL)) {
            x = e->right;
            v = e->left;
        }
        int invert = equal(op, "!=");
        Test t;
        if (v->kind == LITERAL && (equal(v->token.text, "true") || equal(v->token.text, "false"))) {
            t = condition(f, s, x, errors);
            invert ^= equal(v->token.text, "false");
        } else if ((x->kind == CALL || x->kind == VARIABLE) && (v->kind == LITERAL ||
                   (v->kind == NEGATE && v->left->kind == LITERAL))) {
            t = x->kind == CALL ? call(f, s, x, v, errors) : saved_result(f, s, x, v);
        } else goto unknown;
        return invert ? (Test){t.no, t.yes} : t;
    }
unknown:
    s = expression(f, s, e, errors);
    return (Test){s, copy(f, s)};
}

/* Boolean switch arms can refine the same predicates as if statements.
   Keep an unmatched edge for switches without a default. */
static State switch_paths(Flow *f, State s, Expression *subject, SwitchArm *arms,
                          State *errors, Exits *out) {
    int yes = 0, no = 0, fallback = 0;
    for (SwitchArm *a = arms; a; a = a->next) {
        if (a->pattern->kind == SWITCH_DEFAULT) fallback = 1;
        Expression *k = a->pattern->constant;
        if (k && k->kind == LITERAL) {
            yes |= equal(k->token.text, "true");
            no |= equal(k->token.text, "false");
        }
    }
    Test t = {0};
    if (yes || no) t = condition(f, s, subject, errors);
    else s = expression(f, s, subject, errors);
    State unmatched = yes ? (no ? NULL : t.no) : no ? t.yes : s;
    Exits paths = {0};
    for (SwitchArm *a = arms; a; a = a->next) {
        State entry = unmatched;
        if ((yes || no) && a->pattern->constant)
            entry = equal(a->pattern->constant->token.text, "true") ? t.yes : t.no;
        if (out) block(f, copy(f, entry), a->body, &paths);
        else join(f, &paths.path[NORMAL], expression(f, copy(f, entry), a->result, errors));
    }
    if (out) {
        if (!fallback) join(f, &paths.path[NORMAL], unmatched);
        join(f, &paths.path[NORMAL], paths.path[BREAKING]);
        for (int i = CONTINUING; i < EXIT_COUNT; ++i) join(f, &out->path[i], paths.path[i]);
    }
    return paths.path[NORMAL];
}

static State expression(Flow *f, State s, Expression *e, State *errors) {
    if (!s || !e || e->kind == LAMBDA) return s;
    if (e->kind == CALL || (e->kind == BINARY &&
        (equal(e->token.text, "&&") || equal(e->token.text, "||")))) {
        Test t = condition(f, s, e, errors);
        join(f, &t.yes, t.no);
        return t.yes;
    }
    if (e->kind == SWITCH_EXPRESSION)
        return switch_paths(f, s, e->left, e->switch_arms, errors, NULL);
    s = expression(f, s, e->left, errors);
    if (e->kind == TRANSFER) {
        check(f, s, e->left, 0);
        set(f, s, e->left, MOVED);
        return s;
    }
    if (e->kind == BINARY && equal(e->token.text, "??")) {
        join(f, &s, expression(f, copy(f, s), e->right, errors));
        return s;
    }
    s = expression(f, s, e->right, errors);
    for (Expression *a = e->arguments; a; a = a->next)
        s = expression(f, s, a, errors);
    if (e->kind == METHOD && place(f, e->left)) {
        if (equal(e->token.text, "close")) set(f, s, e->left, CLOSED);
        else if (equal(e->token.text, "copyUtf8Z")) {
            /* A closed copy raises a catchable NativeStringError. */
            join(f, errors, s);
            set(f, s, e->left, OPEN);
        }
    } else if (e->kind == METHOD || e->kind == AWAIT || e->kind == INDEX ||
               e->kind == BINARY || e->kind == CAST) {
        join(f, errors, s);
    }
    return s;
}

static State loop(Flow *f, State s, Statement *stmt, Exits *out) {
    State head = s;
    if (stmt->kind == FOR_IN)
        head = expression(f, head, stmt->value, &out->path[THROWING]);
    State after = NULL;
    int changed;
    do {
        Test t = stmt->kind == WHILE ?
            condition(f, copy(f, head), stmt->value, &out->path[THROWING]) :
            (Test){copy(f, head), head};
        join(f, &after, t.no);
        Exits body = {0};
        block(f, t.yes, stmt->body, &body);
        join(f, &after, body.path[BREAKING]);
        join(f, &out->path[RETURNING], body.path[RETURNING]);
        join(f, &out->path[THROWING], body.path[THROWING]);
        changed = join(f, &head, body.path[CONTINUING]);
        changed |= join(f, &head, body.path[NORMAL]);
    } while (changed);
    return after;
}

static State protected_block(Flow *f, State s, Statement *stmt, Exits *out) {
    Exits paths = {0};
    block(f, s, stmt->body, &paths);
    State exceptions = paths.path[THROWING];
    paths.path[THROWING] = NULL;
    int catches_all = 0;
    for (CatchClause *c = stmt->catches; c; c = c->next) {
        block(f, copy(f, exceptions), c->body, &paths);
        catches_all |= c->catch_all;
    }
    if (!catches_all) join(f, &paths.path[THROWING], exceptions);
    /* Finalizers run on every exit. Do not feed a return or a rethrow
       into the state after the try, even when cleanup completes normally. */
    State normal = NULL;
    for (int i = 0; i < EXIT_COUNT; ++i) {
        State edge = paths.path[i];
        if (!edge) continue;
        if (stmt->finally_body) {
            Exits cleanup = {0};
            block(f, edge, stmt->finally_body, &cleanup);
            join(f, &out->path[THROWING], cleanup.path[THROWING]);
            edge = cleanup.path[NORMAL];
        }
        if (i == NORMAL) normal = edge;
        else join(f, &out->path[i], edge);
    }
    return normal;
}

static void block(Flow *f, State s, Statement *stmt, Exits *out) {
    State *errors = &out->path[THROWING];
    for (; s && stmt; stmt = stmt->next) {
        Expression *e = stmt->value;
        switch (stmt->kind) {
        case IF: {
            Test t = condition(f, s, e, errors);
            Exits arms = {0};
            block(f, t.yes, stmt->body, &arms);
            block(f, t.no, stmt->alternative, &arms);
            for (int i = 1; i < EXIT_COUNT; ++i) join(f, &out->path[i], arms.path[i]);
            s = arms.path[NORMAL];
            break;
        }
        case SWITCH:
            s = switch_paths(f, s, e, stmt->switch_arms, errors, out);
            break;
        case WHILE: case FOR_IN:
            s = loop(f, s, stmt, out);
            break;
        case BLOCK: {
            Exits nested = {0};
            block(f, s, stmt->body, &nested);
            for (int i = 1; i < EXIT_COUNT; ++i) join(f, &out->path[i], nested.path[i]);
            s = nested.path[NORMAL];
            break;
        }
        case TRY:
            s = protected_block(f, s, stmt, out);
            break;
        case BREAK: case CONTINUE:
            join(f, &out->path[stmt->kind == BREAK ? BREAKING : CONTINUING], s);
            return;
        case THROW: case RETHROW: case RETURN:
            s = expression(f, s, e, errors);
            join(f, &out->path[stmt->kind == RETURN ? RETURNING : THROWING], s);
            return;
        case OWN: {
            /* Allocation of a replacement wrapper precedes a move. */
            join(f, errors, s);
            s = expression(f, s, e, errors);
            Expression *arg = e ? e->arguments : NULL;
            if (stmt->list_type == LIST_NATIVE_VIEW) check(f, s, arg, 0);
            for (Place *p = f->places; p && s; p = p->next) {
                if (p->declaration != stmt) continue;
                if (p->field) s[p->index] = stmt->local_class ? CLOSED : UNKNOWN;
                else s[p->index] = arg && emit_c_is_null(arg) ? CLOSED :
                                   arg && arg->kind == TRANSFER && !arg->left->weak_access ? OPEN : UNKNOWN;
            }
            break;
        }
        case DECLARE:
            s = expression(f, s, e, errors);
            for (Relation *r = f->relations; s && r; r = r->next)
                if (r->result == stmt) s[r->index] = CURRENT;
            break;
        case ASSIGN: {
            State skipped = (stmt->destination->weak_access ||
                (e && e->kind == TRANSFER && e->left->kind == METHOD && e->left->weak_access))
                ? copy(f, s) : NULL;
            forget_result(f, s, stmt->destination);
            s = expression(f, s, stmt->destination, errors);
            /* Receiver evaluation and result staging can fail before commit. */
            if (stmt->destination->kind == FIELD ||
                (e && e->kind == TRANSFER && e->left->kind != VARIABLE))
                join(f, errors, s);
            s = expression(f, s, e, errors);
            set(f, s, stmt->destination, OPEN);
            join(f, &s, skipped);
            break;
        }
        default:
            s = expression(f, s, e, errors);
            break;
        }
    }
    join(f, &out->path[NORMAL], s);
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
    Exits out = {0};
    block(&f, entry, body, &out);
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
