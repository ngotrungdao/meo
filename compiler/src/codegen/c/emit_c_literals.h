#ifndef MEO_EMIT_C_LITERALS_H
#define MEO_EMIT_C_LITERALS_H

#include <stdio.h>

void emit_c_directive_path(FILE *output, const char *path);
const char *emit_c_quoted_text(const char *begin, const char *end);
const char *emit_c_quoted_source_path(const char *path);

#endif
