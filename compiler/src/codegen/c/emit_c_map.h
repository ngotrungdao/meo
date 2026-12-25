#ifndef MEO_EMIT_C_MAP_H
#define MEO_EMIT_C_MAP_H

#include "core/compiler_internal.h"

const char *emit_c_map_entry_type(MapType *type);
void emit_c_map_type(FILE *output, int *temporary_id, MapType *type);

#endif
