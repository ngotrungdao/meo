#ifndef VO4_EMIT_C_LIBRARY_H
#define VO4_EMIT_C_LIBRARY_H
#include <stdio.h>
void emit_c_library_exports(FILE *output, FILE *header);
int library_export(Function *function);
const char *native_struct_field_type(Binding *field);
void emit_native_transfer_literal_checks(FILE *output, int guard);
void emit_pack_level(FILE *out, int tag, const char *name, const char *item,
                     const char *next);
#endif
