#ifndef VO4_EMIT_C_INFERENCE_H
#define VO4_EMIT_C_INFERENCE_H

#include "compiler_internal.h"

Type emit_c_probe_value_type(Expression *input, Type expected);
Function *emit_c_specialize_bound_method(Expression *expression, Function *method,
                                         StructType *callable);

#endif
