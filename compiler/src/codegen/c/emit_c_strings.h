#ifndef VO4_EMIT_C_STRINGS_H
#define VO4_EMIT_C_STRINGS_H

#include "emit_c_lowering.h"

const char *emit_c_text_helper(EmitCContext *ctx, const char *symbol);
Value emit_c_string_operand(EmitCContext *ctx, Expression *expression);
Value emit_c_conversion_result(EmitCContext *ctx, Expression *expression, Type target, Value result, const char *present);
Value emit_c_lower_string_method(EmitCContext *ctx, Expression *expression);
void emit_c_append_value(EmitCContext *ctx, Value result, Value value);
Value emit_c_lower_template(EmitCContext *ctx, Expression *expression);

#endif
