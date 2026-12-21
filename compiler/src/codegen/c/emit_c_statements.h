#ifndef VO4_EMIT_C_STATEMENTS_H
#define VO4_EMIT_C_STATEMENTS_H

#include "emit_c_lowering.h"

typedef struct ExceptionContext {
    const char *frame;
    const char *boundary;
    Statement *finally_body;
    Binding *outer_locals;
    struct ExceptionContext *previous;
    unsigned atomic_depth;
    FlowState finally_entry;
} ExceptionContext;

typedef struct LoopBoundary {
    const char *owner;
    ExceptionContext *exception_context;
    const struct LoopBoundary *parent;
    int is_loop;
    const char *break_label;
} LoopBoundary;

FlowRoutes emit_c_lower_sequence(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary);
FlowRoutes emit_c_lower_block(EmitCContext *ctx, Function *function, Statement *body, LoopBoundary *loop_boundary);
void emit_c_check_resource_flow(Function *function, Statement *body);
int emit_c_lower_statements(EmitCContext *ctx, Function *function, Statement *body);

#endif
