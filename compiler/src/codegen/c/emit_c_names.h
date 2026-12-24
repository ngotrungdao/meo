#ifndef VO4_EMIT_C_NAMES_H
#define VO4_EMIT_C_NAMES_H

#include "core/compiler_internal.h"

const char *emit_c_format(const char *pattern, ...);
const char *emit_c_name(const char *prefix, const char *name);
const char *emit_c_symbol(const char *prefix, Token name);
const char *emit_c_field_name(Binding *field);

#endif
