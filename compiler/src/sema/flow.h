#ifndef MEO_SEMA_FLOW_H
#define MEO_SEMA_FLOW_H

#include "core/compiler_internal.h"

/* NULL is unreachable. A live path owns an independent, fixed-size
   snapshot, even when every fact is unknown. Snapshots must be safe to
   copy bytewise. The analysis owns any immutable data they reference. */
typedef void *FlowPath;
/* A switch or nested loop must not consume an outer loop's named exit. */
typedef struct FlowJump {
    Token *target;
    int route;
    FlowPath path;
    struct FlowJump *next;
} FlowJump;
typedef struct {
    FlowPath path[FLOW_EXIT_COUNT];
    FlowJump *jumps;
} FlowExits;
typedef struct { FlowPath yes, no; } FlowTest;

typedef struct {
    Statement *iteration;
    SwitchPattern *pattern;
    CatchClause *handler;
} FlowScope;
/* A built-in source is observed once. Item copies can fail on each
   successful advance. Before expansion a custom cursor can also throw. */
typedef enum { ITER_ENUM, ITER_PLAIN, ITER_COPY, ITER_CURSOR, ITER_CALL } IterationEffect;
IterationEffect iteration_effect(Statement *loop);

typedef struct FlowAnalysis FlowAnalysis;
struct FlowAnalysis {
    void *context;
    size_t width;
    /* Monotone join on a finite domain. Return true only on change. */
    int (*merge)(void *to, const void *from, size_t width);
    FlowTest (*condition)(FlowAnalysis *, FlowPath, Expression *, FlowPath *errors);
    FlowPath (*expression)(FlowAnalysis *, FlowPath, Expression *, FlowPath *errors);
    FlowPath (*statement)(FlowAnalysis *, FlowPath, Statement *, FlowPath *errors);
    struct FlowScratch *scratch;
    void (*iteration_failure)(FlowAnalysis *, FlowPath, FlowPath *, IterationEffect);
    void (*protect)(FlowAnalysis *, FlowPath, Statement *, FlowExits *, FlowPath *);
    void (*returning)(FlowAnalysis *, FlowPath, Statement *);
    void (*raise)(FlowAnalysis *, FlowPath, Statement *, FlowPath *);
    void (*scope)(FlowAnalysis *, FlowPath, Statement *, FlowExits *, FlowScope);
    /* A null pattern denotes the unmatched path. */
    FlowPath (*arm)(FlowAnalysis *, FlowPath, Expression *, SwitchArm *, SwitchPattern *);
};

FlowPath flow_copy(FlowAnalysis *a, FlowPath from);
int flow_join(FlowAnalysis *a, FlowPath *to, FlowPath from);
void flow_jump(FlowAnalysis *a, FlowExits *out, Token *target, int route, FlowPath path);
FlowPath flow_protected(FlowAnalysis *a, FlowPath entry, Statement *stmt,
                        FlowExits *out);
FlowPath flow_loop(FlowAnalysis *a, FlowPath head, Statement *stmt, FlowExits *out);
void flow_sequence(FlowAnalysis *a, FlowPath entry, Statement *body, FlowExits *out);
void flow_block(FlowAnalysis *a, FlowPath entry, Statement *body, FlowExits *out);
FlowPath flow_switch(FlowAnalysis *a, FlowPath entry, Expression *subject,
                     SwitchArm *arms, FlowPath *errors, FlowExits *out);

#endif
