#ifndef VO4_EMIT_C_BUILTIN_H
#define VO4_EMIT_C_BUILTIN_H

#include "emit_c_lowering.h"

Value emit_c_builtin_file(EmitCContext *ctx, Expression *call, Function *function);
Value emit_c_builtin_console(EmitCContext *ctx, Expression *call, Function *function);
Value emit_c_builtin_process(EmitCContext *ctx, Expression *call, Function *function);
Value emit_c_runtime_index(EmitCContext *ctx, Expression *e, Binding *binding, Expression *assignment);
BuiltinMethod emit_c_resolve_builtin_method(EmitCContext *ctx, Expression *e, Binding *receiver);
Value emit_c_runtime_method(EmitCContext *ctx, Expression *expression, Binding *binding, Type result_type);
void emit_c_tcp_local(EmitCContext *ctx, Statement *statement);
void emit_c_builtin_process_error(EmitCContext *ctx, Token token, Module *module, const char *result);

#endif
