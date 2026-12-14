#ifndef VO4_SEMA_INTERNAL_H
#define VO4_SEMA_INTERNAL_H

#include "compiler_internal.h"
#include "compiler.h"

Function *find_struct_method(StructType *structure, const char *name);
Function *find_function_with_arity(Token name, unsigned count);
Function *find_own_method(Class *owner, const char *name);
Binding *find_field(Class *owner, const char *name);
Binding *find_static_field(Class *owner, const char *name);
Class *weak_result_class(Function *function);
void validate_parameters(Function *function);
void order_classes(void);
void validate_inheritance(Class *class_type);
void validate_contracts(Class *class_type);
void validate_class_members(Class *class_type);
void validate_structs(void);
void infer_struct_mutation(void);

#endif
