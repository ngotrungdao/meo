#ifndef VO4_SEMA_FLOW_H
#define VO4_SEMA_FLOW_H

#include "compiler_internal.h"

/* NULL is unreachable. A live path owns an independent, fixed-size
   snapshot, even when every fact is unknown. Snapshots must be safe to
   copy bytewise. The analysis owns any immutable data they reference. */
typedef void *FlowPath;
typedef enum {
    FLOW_NORMAL, FLOW_BREAK, FLOW_CONTINUE, FLOW_RETURN, FLOW_THROW, FLOW_EXIT_COUNT
} FlowExit;
typedef struct { FlowPath path[FLOW_EXIT_COUNT]; } FlowExits;
typedef struct { FlowPath yes, no; } FlowTest;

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
};

FlowPath flow_copy(FlowAnalysis *a, FlowPath from);
int flow_join(FlowAnalysis *a, FlowPath *to, FlowPath from);
void flow_block(FlowAnalysis *a, FlowPath entry, Statement *body, FlowExits *out);
FlowPath flow_switch(FlowAnalysis *a, FlowPath entry, Expression *subject,
                     SwitchArm *arms, FlowPath *errors, FlowExits *out);

#endif
