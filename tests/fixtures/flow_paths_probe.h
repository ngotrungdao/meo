/* A second domain: keep only proofs true on every incoming path.
   Unlike resource states these facts intersect, rather than union. */
#include "sema/flow.h"

typedef struct {
    unsigned visits, finalized;
    FlowPath first_slot;
} PathProbe;

static int intersect_proofs(void *to, const void *from, size_t width) {
    (void)width;
    unsigned old = *(unsigned *)to;
    *(unsigned *)to &= *(const unsigned *)from;
    return old != *(unsigned *)to;
}

static FlowTest split_proofs(FlowAnalysis *a, FlowPath s, Expression *e, FlowPath *errors) {
    (void)e;
    (void)errors;
    return (FlowTest){s, flow_copy(a, s)};
}

static FlowPath read_proofs(FlowAnalysis *a, FlowPath s, Expression *e, FlowPath *errors) {
    (void)a;
    (void)e;
    (void)errors;
    return s;
}

static FlowPath update_proofs(FlowAnalysis *a, FlowPath s, Statement *stmt, FlowPath *errors) {
    (void)errors;
    PathProbe *probe = a->context;
    unsigned *bits = s;
    if (stmt->kind == ASSIGN) {
        /* Drop one proof per iteration until the loop header stabilizes. */
        if (++probe->visits > 4) fail("flow loop did not converge");
        if (!probe->first_slot) probe->first_slot = s;
        if (probe->first_slot != s) fail("loop did not reuse scratch storage");
        *bits &= *bits - 1;
    } else if (stmt->kind == INVOKE) {
        ++probe->finalized;
        *bits &= ~1u;
    } else {
        fail("unreachable statement was visited");
    }
    return s;
}

static void check_flow_paths(void) {
    PathProbe probe = {0};
    FlowAnalysis analysis = {
        .context = &probe, .width = sizeof(unsigned), .merge = intersect_proofs,
        .condition = split_proofs, .expression = read_proofs, .statement = update_proofs
    };
    unsigned live = 7, empty = 0;
    FlowPath joined = NULL;
    if (flow_join(&analysis, &joined, NULL) ||
        !flow_join(&analysis, &joined, &live) || joined == &live ||
        flow_join(&analysis, &joined, &live) || !flow_join(&analysis, &joined, &empty) ||
        !joined || *(unsigned *)joined || live != 7)
        fail("flow join confused an empty state with an unreachable path");

    Statement dead = {.kind = DECLARE};
    Statement again = {.kind = CONTINUE, .next = &dead};
    Statement write = {.kind = ASSIGN, .next = &again};
    Statement loop = {.kind = WHILE, .body = &write};
    FlowExits exits = {0};
    flow_block(&analysis, &live, &loop, &exits);
    if (probe.visits != 4 || !exits.path[FLOW_NORMAL] ||
        *(unsigned *)exits.path[FLOW_NORMAL] || exits.path[FLOW_CONTINUE] || analysis.scratch)
        fail("incorrect loop convergence or continue routing");

    Statement cleanup = {.kind = INVOKE};
    Statement jump = {.kind = RETURN, .next = &dead};
    Statement guarded = {.kind = TRY, .body = &jump, .finally_body = &cleanup};
    const StatementKind kinds[] = {RETURN, THROW, RETHROW, BREAK, CONTINUE};
    const FlowExit targets[] = {FLOW_RETURN, FLOW_THROW, FLOW_THROW, FLOW_BREAK, FLOW_CONTINUE};
    for (unsigned i = 0; i < sizeof kinds / sizeof *kinds; ++i) {
        jump.kind = kinds[i];
        live = 7;
        exits = (FlowExits){0};
        flow_block(&analysis, &live, &guarded, &exits);
        for (int k = 0; k < FLOW_EXIT_COUNT; ++k)
            if (k == (int)targets[i] ? !exits.path[k] || *(unsigned *)exits.path[k] != 6 :
                                       exits.path[k] != NULL)
                fail("wrong exit after finally");
        if (probe.finalized != i + 1) fail("finally must run once per exit");
    }

    Statement returning = {.kind = RETURN};
    Statement conditional = {.kind = IF, .body = &returning, .alternative = &cleanup};
    exits = (FlowExits){0};
    flow_block(&analysis, &live, &conditional, &exits);
    if (!exits.path[FLOW_NORMAL] || !exits.path[FLOW_RETURN] ||
        *(unsigned *)exits.path[FLOW_NORMAL] != 6 || *(unsigned *)exits.path[FLOW_RETURN] != 7)
        fail("return contaminated normal fallthrough");
}
