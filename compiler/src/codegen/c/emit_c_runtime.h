#ifndef VO4_EMIT_C_RUNTIME_H
#define VO4_EMIT_C_RUNTIME_H

#include <stdio.h>

void emit_c_runtime_prefix(FILE *output);
int emit_c_uses_process(void);
void emit_c_runtime_after_types(FILE *output, int process_children);

#endif
