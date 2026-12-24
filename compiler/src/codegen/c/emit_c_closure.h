#ifndef VO4_EMIT_C_CLOSURE_H
#define VO4_EMIT_C_CLOSURE_H

#include "core/compiler_internal.h"

struct EmitCContext;

Class *emit_c_prepare_closure(Expression *expression, StructType *callable);
const char *emit_c_launch_task(struct EmitCContext *ctx, Expression *expression, Class *type,
                               const char *slot);
Value emit_c_lower_lambda(struct EmitCContext *ctx, Expression *expression, Type expected,
                          const char *strong_owner_name, const char **environment_out,
                          const char **owner_entry_out);
Value emit_c_lower_embedded_closure_create(struct EmitCContext *ctx, Expression *method, Binding *field);

#endif
