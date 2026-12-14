#ifndef VO4_EMIT_C_CALLABLE_H
#define VO4_EMIT_C_CALLABLE_H

#include "compiler_internal.h"

typedef struct CallableWrapper CallableWrapper;
struct EmitCContext;
typedef struct {
    Expression *input;
    Binding *parameter;
    unsigned index;
} CallArgument;

const char *emit_c_function_name(Function *function);
int emit_c_callable_matches_function(StructType *callable, Function *function);
const char *emit_c_register_callable_wrapper(CallableWrapper **wrappers, StructType *callable,
                                             Function *function);
void emit_c_callable_wrappers(FILE *output, CallableWrapper *wrappers);
const char *emit_c_dispatch_name(Function *root);
CallArgument *emit_c_bind_call_arguments(Expression *argument, Function *function, unsigned count);
Function *emit_c_function_for_callable(Token name, StructType *callable);
Value emit_c_lower_callable_call(struct EmitCContext *ctx, Expression *e, StructType *callable,
                                 Binding *binding);

#endif
