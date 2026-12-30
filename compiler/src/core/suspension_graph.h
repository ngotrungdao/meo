#ifndef MEO_SUSPENSION_GRAPH_H
#define MEO_SUSPENSION_GRAPH_H

#include "compiler_internal.h"

/* Analysis and lowering share these arena-backed nodes through Function
   and Statement. Keep their layout identical across compilation units. */
typedef struct SuspensionCall Call;
typedef struct SuspensionNode Node;
typedef struct Instance Instance;
typedef struct Target Target;
typedef struct Variable Variable;

struct SuspensionCall {
    Function *direct;
    CallArgument *bound;
    Expression *indirect;
    const char *name;
    int cleanup, launch, exact;
    const char *atomic;
    Call *next;
};

/* Immutable sets. NULL is the empty set (including a result still pending).
   Unknown is distinct: reading mutable storage cannot prove a safe target. */
struct Target {
    Function *function;
    Variable *captures;
    Target *next;
};

struct Variable {
    const char *name;
    Target *values;
    Variable *next;
};

typedef struct User {
    Instance *caller;
    struct User *next;
} User;

struct Instance {
    Function *function;
    Variable *inputs;
    Target *returns;
    const char *operation;
    const char *atomic_restriction;
    int enters_reply, creates_isolate;
    User *users;
    int queued;
    Instance *next, *pending;
};

struct SuspensionNode {
    Function *function;
    const char *operation;
    const char *atomic_restriction;
    int enters_reply, creates_isolate;
    Target *dispatch, *closures, *direct;
    Call *initializers;
    int has_restricted_calls, registered;
    Instance *instances;
    Node *next;
};

#endif
