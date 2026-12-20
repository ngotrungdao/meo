#ifndef VO4_EMIT_C_STATICS_H
#define VO4_EMIT_C_STATICS_H

#include "emit_c_lowering.h"

const char *emit_c_static_field_getter(Binding *field);
void emit_c_check_static_cycles(void);
void emit_c_static_declarations(EmitCContext *ctx);
void emit_c_static_initializer(EmitCContext *ctx, Binding *field);

#endif
