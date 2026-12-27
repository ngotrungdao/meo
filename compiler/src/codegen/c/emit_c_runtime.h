#ifndef MEO_EMIT_C_RUNTIME_H
#define MEO_EMIT_C_RUNTIME_H

#include <stdio.h>

void emit_c_runtime_prefix(FILE *output, const char *late_source, unsigned features, int source_headers);
void emit_c_runtime_after_types(FILE *output, unsigned features);

#endif
