#ifndef MEO_EMIT_C_BUILTIN_H
#define MEO_EMIT_C_BUILTIN_H

#include "emit_c_lowering.h"

void emit_utf8_error(EmitCContext *ctx, Expression *call, const char *result);
Value emit_c_runtime_index(EmitCContext *ctx, Expression *e, Binding *binding, Expression *assignment);
BuiltinMethod emit_c_resolve_builtin_method(EmitCContext *ctx, Expression *e, Binding *receiver);
Value emit_c_runtime_method(EmitCContext *ctx, Expression *expression, Binding *binding, BuiltinMethod resolved);
void emit_c_ready_local(EmitCContext *ctx, Statement *statement);

#endif
