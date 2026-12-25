#ifndef MEO_EMIT_C_MAP_OPERATIONS_INTERNAL_H
#define MEO_EMIT_C_MAP_OPERATIONS_INTERNAL_H

#include "emit_c_lowering.h"

void emit_c_map_embedded_store(EmitCContext *ctx, MapType *map, Expression *creation,
                               const char *receiver, const char *held, const char *staged,
                               const char *weak_key, int replacing);
void emit_c_map_embedded_key_store(EmitCContext *ctx, MapType *map, Expression *creation,
                                   Expression *value, const char *receiver, const char *observation,
                                   const char *staged, const char *result);

#endif
