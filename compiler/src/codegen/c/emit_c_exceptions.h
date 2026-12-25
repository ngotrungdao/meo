#ifndef MEO_EMIT_C_EXCEPTIONS_H
#define MEO_EMIT_C_EXCEPTIONS_H

#include "emit_c_statements.h"

void emit_c_throw(EmitCContext *ctx, Expression *payload, const char *path, int line);

void emit_c_exception_unwind_until(EmitCContext *ctx, ExceptionContext *boundary,
                                   const char *return_slot, Type return_type);
FlowRoutes emit_c_lower_try(EmitCContext *ctx, Function *function, Statement *statement,
                     LoopBoundary *loop_boundary);

#endif
