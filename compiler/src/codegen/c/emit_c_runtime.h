#ifndef VO4_EMIT_C_RUNTIME_H
#define VO4_EMIT_C_RUNTIME_H

#include <stdio.h>

void emit_c_runtime_prefix(FILE *output, const char *text_source, const char *case_source);
void emit_c_runtime_after_types(FILE *output);

#endif
