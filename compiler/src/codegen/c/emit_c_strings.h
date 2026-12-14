#ifndef VO4_EMIT_C_STRINGS_H
#define VO4_EMIT_C_STRINGS_H

#include "emit_c_lowering.h"

Value emit_c_string_operand(EmitCContext *ctx, Expression *expression);
void emit_c_conversion_failure(EmitCContext *ctx, Expression *expression, const char *present);
Value emit_c_lower_string_method(EmitCContext *ctx, Expression *expression);
Value emit_c_lower_template(EmitCContext *ctx, Expression *expression);
void emit_c_lowering_print_expression(EmitCContext *ctx, Expression *expression);

#endif
