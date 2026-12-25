#ifndef MEO_EMIT_C_STRINGS_H
#define MEO_EMIT_C_STRINGS_H

#include "emit_c_lowering.h"

Value emit_c_string_operand(EmitCContext *ctx, Expression *expression);
Value emit_c_conversion_result(EmitCContext *ctx, Expression *expression, Type target, Value result, const char *present);
Value emit_c_lower_string_method(EmitCContext *ctx, Expression *expression);
void emit_c_append_value(EmitCContext *ctx, Value result, Value value, Function *target);
Value emit_c_lower_template(EmitCContext *ctx, Expression *expression);

#endif
