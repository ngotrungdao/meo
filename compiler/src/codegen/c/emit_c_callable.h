#ifndef MEO_EMIT_C_CALLABLE_H
#define MEO_EMIT_C_CALLABLE_H

#include "core/compiler_internal.h"

typedef struct CallableWrapper CallableWrapper;
struct EmitCContext;
const char *emit_c_function_name(Function *function);
const char *emit_c_register_callable_wrapper(struct EmitCContext *ctx, StructType *callable,
                                             Function *function);
void emit_c_callable_wrappers(FILE *output, CallableWrapper *wrappers);
const char *emit_c_dispatch_name(Function *root);
Value emit_c_lower_callable_call(struct EmitCContext *ctx, Expression *e, StructType *callable,
                                 Binding *binding);

#endif
