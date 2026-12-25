#ifndef MEO_EMIT_C_OPERATORS_H
#define MEO_EMIT_C_OPERATORS_H

#include "emit_c_lowering.h"

Value emit_c_lower_operator(EmitCContext *ctx, Expression *expression, Type expected);

#endif
