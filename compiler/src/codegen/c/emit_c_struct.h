#ifndef VO4_EMIT_C_STRUCT_H
#define VO4_EMIT_C_STRUCT_H

#include "core/compiler_internal.h"

void emit_c_struct(FILE *output, StructType *structure);
void emit_c_struct_collection_copies(FILE *output);
void emit_c_class_copies(FILE *out);
void emit_c_exception_type(FILE *output, StructType *structure);

#endif
