#ifndef VO4_SEMA_INTERNAL_H
#define VO4_SEMA_INTERNAL_H

#include "compiler_internal.h"
#include "compiler.h"

Function *find_struct_method(StructType *structure, const char *name);
Function *find_own_method(Class *owner, const char *name);
Binding *find_field(Class *owner, const char *name);
Binding *find_static_field(Class *owner, const char *name);
Class *weak_result_class(Function *function);
void validate_parameters(Function *function);
void validate_specializations(void);
Function *specialize_reference(Expression *expression, Function *method, StructType *callable);
Type numeric_default(Expression *input);
Type inference_hint(Expression *input);
StructType *infer_struct_constructor(Expression *call, Type expected, int required);
void bind_parameters(Function *function);
extern FlowState current_flow;
typedef struct LambdaScope {
    Binding *locals, *declared;
    FlowState flow;
    int this_live;
} LambdaScope;
LambdaScope enter_lambda_scope(Function *lambda);
void leave_lambda_scope(LambdaScope outer);
Binding *lookup_binding(Expression *e);
Binding *object_binding_expected(Expression *e, Class *expected);
Function *resolve_call_target(Expression *e, Function *method, Type expected, Class *weak, int required);
StructType *callable_receiver(Expression *e, Binding **local);
Function *lookup_result_method(Expression *e);
void order_classes(void);
void validate_inheritance(Class *class_type);
void validate_contracts(Class *class_type);
void validate_class_members(Class *class_type);
typedef struct {
    Type type;
    int child;
    Class *referent;
} CollectionMember;

typedef struct {
    const char *name;
    unsigned count;
    CollectionMember members[2];
} CollectionShape;

CollectionShape collection_shape(int tag, Class *leaf);
CollectionMember indexed_member(Binding *receiver);
void validate_structs(void);
void infer_struct_mutation(void);

#endif
