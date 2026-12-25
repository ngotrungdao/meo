#ifndef MEO_EMIT_C_SWITCH_H
#define MEO_EMIT_C_SWITCH_H

#include "emit_c_lowering.h"

Value emit_c_switch_expression(EmitCContext *ctx, Expression *expression, Type expected);

#endif
