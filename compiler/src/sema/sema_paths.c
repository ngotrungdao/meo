#include "flow.h"
#include <string.h>

/* A loop pass borrows scratch slots at its nesting depth. Only joins into
   the parent survive a pass. Repeated visits reuse the same high-water
   mark. All storage belongs to the compiler arena, including on failure. */
typedef struct FlowSlot {
    FlowPath data;
    struct FlowSlot *next;
} FlowSlot;

typedef struct FlowScratch {
    FlowSlot *first, **cursor;
    struct FlowScratch *child;
} FlowScratch;

static void *flow_storage(FlowAnalysis *a, size_t size) {
    FlowScratch *pool = a->scratch;
    if (!pool) return allocate(size);
    FlowSlot *slot = *pool->cursor;
    if (!slot) {
        slot = allocate(sizeof(*slot));
        slot->data = allocate(a->width > sizeof(FlowJump) ? a->width : sizeof(FlowJump));
        *pool->cursor = slot;
    }
    pool->cursor = &slot->next;
    return slot->data;
}

FlowPath flow_copy(FlowAnalysis *a, FlowPath from) {
    return from ? memcpy(flow_storage(a, a->width), from, a->width) : NULL;
}

int flow_join(FlowAnalysis *a, FlowPath *to, FlowPath from) {
    if (!from) return 0;
    if (*to) return a->merge(*to, from, a->width);
    *to = flow_copy(a, from);
    return 1;
}

void flow_jump(FlowAnalysis *a, FlowExits *out, Token *target, int route, FlowPath path) {
    if (!path) return;
    if (!target) {
        flow_join(a, &out->path[route], path);
        return;
    }
    FlowJump *j = out->jumps;
    while (j && (j->target != target || j->route != route)) j = j->next;
    if (!j) {
        j = flow_storage(a, sizeof(*j));
        *j = (FlowJump){target, route, NULL, out->jumps};
        out->jumps = j;
    }
    flow_join(a, &j->path, path);
}

static FlowPath forward(FlowAnalysis *a, FlowExits *out, FlowExits *inner) {
    for (int i = 0; i < FLOW_EXIT_COUNT; ++i)
        if (i != FLOW_NORMAL) flow_join(a, &out->path[i], inner->path[i]);
    for (FlowJump *j = inner->jumps; j; j = j->next)
        flow_jump(a, out, j->target, j->route, j->path);
    return inner->path[FLOW_NORMAL];
}

static void scoped_block(FlowAnalysis *a, FlowPath entry, Statement *body,
                         FlowExits *out, FlowScope scope) {
    if (!entry) return;
    if (a->scope) a->scope(a, entry, body, out, scope);
    else flow_sequence(a, entry, body, out);
}

void flow_block(FlowAnalysis *a, FlowPath entry, Statement *body, FlowExits *out) {
    scoped_block(a, entry, body, out, (FlowScope){0});
}

/* Boolean arms can reuse predicate refinement. A switch consumes its
   own break, but continue still targets the surrounding loop. */
FlowPath flow_switch(FlowAnalysis *a, FlowPath entry, Expression *subject,
                     SwitchArm *arms, FlowPath *errors, FlowExits *out) {
    int yes = 0, no = 0, fallback = 0;
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
        if (arm->pattern->kind == SWITCH_DEFAULT) fallback = 1;
        Expression *k = arm->pattern->constant;
        if (!a->arm && k && k->kind == LITERAL) {
            yes |= equal(k->token.text, "true");
            no |= equal(k->token.text, "false");
        }
    }
    FlowTest t = {0};
    if (yes || no) t = a->condition(a, entry, subject, errors);
    else entry = a->expression(a, entry, subject, errors);
    /* Computed case values are staged before dispatch, even when the
       subject itself is just a local read. */
    if (a->arm && entry) {
        for (SwitchArm *arm = arms; arm; arm = arm->next)
            if (arm->pattern->constant)
                a->expression(a, entry, arm->pattern->constant, errors);
    }
    FlowPath unmatched = yes ? (no ? NULL : t.no) : no ? t.yes : entry;
    if (a->arm && !fallback && entry)
        unmatched = a->arm(a, entry, subject, arms, NULL);
    FlowExits paths = {0};
    for (SwitchArm *arm = arms; arm; arm = arm->next) {
        FlowPath path = unmatched;
        if ((yes || no) && arm->pattern->constant)
            path = equal(arm->pattern->constant->token.text, "true") ? t.yes : t.no;
        path = a->arm && entry ? a->arm(a, entry, subject, arms, arm->pattern) : flow_copy(a, path);
        if (!path) continue;
        if (out) scoped_block(a, path, arm->body, &paths, (FlowScope){.pattern = arm->pattern});
        else flow_join(a, &paths.path[FLOW_NORMAL], a->expression(a, path, arm->result, errors));
    }
    if (!out) return paths.path[FLOW_NORMAL];
    if (!fallback && !(arms && arms->exhaustive)) flow_join(a, &paths.path[FLOW_NORMAL], unmatched);
    flow_join(a, &paths.path[FLOW_NORMAL], paths.path[FLOW_BREAK]);
    paths.path[FLOW_BREAK] = NULL;
    return forward(a, out, &paths);
}

static void iteration_error(FlowAnalysis *a, FlowPath entry, FlowExits *out, IterationEffect effect) {
    if (!entry || (effect != ITER_COPY && effect != ITER_CALL)) return;
    FlowPath *errors = &out->path[FLOW_THROW];
    if (a->iteration_failure) a->iteration_failure(a, entry, errors, effect);
    else flow_join(a, errors, entry);
}

FlowPath flow_loop(FlowAnalysis *a, FlowPath head, Statement *stmt, FlowExits *out) {
    IterationEffect effect = ITER_ENUM;
    if (stmt->kind == FOR_IN) {
        effect = iteration_effect(stmt);
        if (effect != ITER_ENUM) {
            head = a->expression(a, head, stmt->value, &out->path[FLOW_THROW]);
            /* Observation and cursor construction happen once. Even a
               proven step says nothing about the constructor. */
            int cursor = effect == ITER_CURSOR || effect == ITER_CALL;
            iteration_error(a, head, out, cursor ? ITER_CALL : ITER_COPY);
            if (effect == ITER_CURSOR) effect = ITER_COPY;
        }
    }
    if (!head) return NULL;
    FlowScratch *parent = a->scratch;
    FlowScratch root = {0};
    FlowScratch *pool = &root;
    if (parent) {
        if (!parent->child) parent->child = allocate(sizeof(*pool));
        pool = parent->child;
    }
    FlowPath after = NULL;
    int changed;
    do {
        a->scratch = pool;
        pool->cursor = &pool->first;
        FlowExits body = {0};
        FlowTest t = stmt->kind == WHILE ?
            a->condition(a, flow_copy(a, head), stmt->value, &body.path[FLOW_THROW]) :
            (FlowTest){flow_copy(a, head), head};
        /* Exhaustion skips item staging. Fallthrough and continue both
           revisit this failure edge with the merged header facts. */
        iteration_error(a, t.yes, &body, effect);
        scoped_block(a, t.yes, stmt->body, &body,
                     (FlowScope){.iteration = stmt->kind == FOR_IN ? stmt : NULL});
        /* Copy escaping paths into the parent pool before this loop's
           scratch is reused. Only a matching label feeds this header. */
        for (FlowJump *j = body.jumps; j; j = j->next)
            if (j->target == stmt->loop_label)
                flow_join(a, &body.path[j->route], j->path);
        a->scratch = parent;
        for (FlowJump *j = body.jumps; j; j = j->next)
            if (j->target != stmt->loop_label)
                flow_jump(a, out, j->target, j->route, j->path);
        flow_join(a, &after, t.no);
        flow_join(a, &after, body.path[FLOW_BREAK]);
        flow_join(a, &out->path[FLOW_RETURN], body.path[FLOW_RETURN]);
        flow_join(a, &out->path[FLOW_THROW], body.path[FLOW_THROW]);
        changed = flow_join(a, &head, body.path[FLOW_CONTINUE]);
        changed |= flow_join(a, &head, body.path[FLOW_NORMAL]);
    } while (changed);
    return after;
}

FlowPath flow_protected(FlowAnalysis *a, FlowPath entry, Statement *stmt,
                        FlowExits *out) {
    FlowExits paths = {0};
    if (a->protect) {
        a->protect(a, entry, stmt, &paths, &out->path[FLOW_THROW]);
    } else {
        flow_block(a, entry, stmt->body, &paths);
        FlowPath exceptions = paths.path[FLOW_THROW];
        paths.path[FLOW_THROW] = NULL;
        for (CatchClause *c = stmt->catches; c; c = c->next) {
            scoped_block(a, flow_copy(a, exceptions), c->body, &paths, (FlowScope){.handler = c});
            if (c->catch_all) exceptions = NULL;
        }
        flow_join(a, &paths.path[FLOW_THROW], exceptions);
    }
    if (stmt->finally_body) {
        /* Resume the incoming exit only when its cleanup completes normally.
           A new throw must not run this same finalizer a second time. */
        for (int i = 0; i < FLOW_EXIT_COUNT; ++i) {
            if (!paths.path[i]) continue;
            FlowExits cleanup = {0};
            flow_block(a, paths.path[i], stmt->finally_body, &cleanup);
            flow_join(a, &out->path[FLOW_THROW], cleanup.path[FLOW_THROW]);
            paths.path[i] = cleanup.path[FLOW_NORMAL];
        }
        for (FlowJump *j = paths.jumps; j; j = j->next) {
            FlowExits cleanup = {0};
            flow_block(a, j->path, stmt->finally_body, &cleanup);
            flow_join(a, &out->path[FLOW_THROW], cleanup.path[FLOW_THROW]);
            j->path = cleanup.path[FLOW_NORMAL];
        }
    }
    return forward(a, out, &paths);
}

void flow_sequence(FlowAnalysis *a, FlowPath s, Statement *stmt, FlowExits *out) {
    FlowPath *errors = &out->path[FLOW_THROW];
    for (; s && stmt; stmt = stmt->next) {
        switch (stmt->kind) {
        case IF: {
            FlowTest t = a->condition(a, s, stmt->value, errors);
            FlowExits arms = {0};
            flow_block(a, t.yes, stmt->body, &arms);
            flow_block(a, t.no, stmt->alternative, &arms);
            s = forward(a, out, &arms);
            break;
        }
        case SWITCH:
            s = flow_switch(a, s, stmt->value, stmt->switch_arms, errors, out);
            break;
        case WHILE: case FOR_IN:
            s = flow_loop(a, s, stmt, out);
            break;
        case BLOCK: {
            FlowExits nested = {0};
            flow_block(a, s, stmt->body, &nested);
            s = forward(a, out, &nested);
            break;
        }
        case TRY:
            s = flow_protected(a, s, stmt, out);
            break;
        case BREAK: case CONTINUE:
            flow_jump(a, out, stmt->loop_label, stmt->kind == BREAK ? FLOW_BREAK : FLOW_CONTINUE, s);
            return;
        case THROW: case RETHROW: case RETURN:
            if (stmt->kind != RETURN && a->raise) {
                a->raise(a, s, stmt, errors);
                return;
            }
            if (stmt->value) s = a->expression(a, s, stmt->value, errors);
            if (stmt->kind == RETURN && s && a->returning) a->returning(a, s, stmt);
            flow_join(a, &out->path[stmt->kind == RETURN ? FLOW_RETURN : FLOW_THROW], s);
            return;
        default:
            s = a->statement(a, s, stmt, errors);
            break;
        }
    }
    flow_join(a, &out->path[FLOW_NORMAL], s);
}
