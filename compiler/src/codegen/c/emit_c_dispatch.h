#ifndef MEO_EMIT_C_DISPATCH_H
#define MEO_EMIT_C_DISPATCH_H

#include "core/compiler_internal.h"

typedef struct InterfaceCast InterfaceCast;

int emit_c_direct_struct_receiver(Function *function);
int emit_c_is_entry(Function *function);
const char *emit_c_entry_return(void);
const char *emit_c_parameter_name(Binding *parameter);
int emit_c_has_call_site(Function *function);
void emit_c_site_signature(FILE *output, Function *function);
void emit_c_signature(FILE *output, Function *function);
void emit_c_validation_declaration(FILE *output, Function *function);
int emit_c_has_library_inout(Function *function);
const char *emit_c_inout_name(Function *function);
void emit_c_inout_signature(FILE *output, Function *function);
void emit_c_inout_copyback(FILE *output, Function *function);
void emit_c_virtual_dispatch(FILE *output, Function *root);
const char *emit_c_type_match(FILE *output, int *temporary_id, InterfaceCast **casts,
                              const char *target, Class *matched);
void emit_c_interface_casts(FILE *output, InterfaceCast *casts);

#endif
