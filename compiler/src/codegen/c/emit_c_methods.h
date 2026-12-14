#ifndef VO4_EMIT_C_METHODS_H
#define VO4_EMIT_C_METHODS_H

#include "emit_c_lowering.h"

Value emit_c_lower_method_expression(EmitCContext *ctx, Expression *expression, Type expected);
Value emit_c_lower_index(EmitCContext *ctx, Expression *expression);

#endif
