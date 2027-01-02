#ifndef MEO_SEMA_INTERNAL_H
#define MEO_SEMA_INTERNAL_H

#include "core/compiler_internal.h"
#include "compiler.h"

StructType *stored_record(Type type, int tag);
void check_class_record(Type type, int tag, Token site);
void check_method_records(Function *method);
void require_capture(Function *lambda, Binding *local, const Token *use);
void require_record_field(Binding *field);
void require_struct_collection(Binding *field, Expression *arg);
void validate_library_abi_type(Type type, const char *role, int direct);
int validate_export_collection(int tag, int mutable);

Function *find_struct_method(StructType *structure, const char *name);
Function *find_own_method(Class *owner, const char *name);
Binding *find_field(Class *owner, const char *name);
Function *transfer_release(Expression *input, const char *local_error);
void check_resource_assignment(Expression *dest, Binding *binding, Expression *input);
void check_local_return(Expression *value, Type result);
void require_field_receiver(Expression *parent);
int flow_local_target(Expression *value);
void expose_weak_source(Expression *value, Function *target);
Binding *find_static_field(Class *owner, const char *name);
Class *weak_result_class(Function *function);
void validate_parameters(Function *function);
void validate_specializations(void);
Function *specialize_reference(Expression *expression, Function *method, StructType *callable);
Type expression_storage_type(Expression *e);
int optional_slot(Expression *e, Type storage);
Type flow_expression_type(Expression *subject);
int runtime_types_overlap(Class *a, Class *b);
void check_number(Expression *e, Type type);
void validate_switch(Expression *source, SwitchArm *arms, int expression_switch);
Type numeric_default(Expression *input);
Type inference_hint(Expression *input);
void bind_parameters(Function *function);
void validate_iterator(Class *source);
typedef struct CursorProof {
    Class *cursor;
    Function *function;
    struct CursorProof *next;
} CursorProof;

int cursor_allocation_only(Class *cursor);
Class *declared_generic_result(Expression *call, GenericSignature *sig,
                               CollectionMember (*source)(Expression *));
void validate_indexed(Class *source);
BuiltinMethod builtin_method_signature(Expression *e, Binding *receiver, ReferenceTraits traits);
Function *index_accessor(Expression *e, Binding *receiver, int write);
void resolve_iteration(Statement *s, unsigned *next_id);
Type declaration_type(Statement *s, Class **owner);
typedef struct SemanticScope {
    Binding *locals, *declared;
    FlowState flow;
    int this_live;
    Function *semantic_function;
} SemanticScope;
SemanticScope save_scope(void);
SemanticScope enter_lambda_scope(Function *lambda);
void restore_scope(SemanticScope outer);
Binding *lookup_binding(Expression *e);
Binding *projection_storage(Expression *e);
unsigned read_ownership(Expression *e, const Binding *slot);
Type guarded_read_type(Expression *e, Type result);
Binding *object_binding_expected(Expression *e, Class *expected);
Function *resolve_call_target(Expression *e, Function *method, Type expected, Class *weak, int required);
StructType *callable_receiver(Expression *e, Binding **local);
Function *lookup_result_method(Expression *e);
void order_classes(void);
void validate_inheritance(Class *class_type);
void validate_contracts(Class *class_type);
void validate_class_members(Class *class_type);

void sema_effects_begin_function(Function *function);
void sema_effects_end_function(void);
void sema_effects_enter_function_scope(Function *function);
void sema_effects_leave_function_scope(void);
void sema_effects_enter_static(Binding *field);
void sema_effects_leave_static(void);
void sema_effects_set_statement(Statement *statement);
void sema_effects_enter_finally(void);
void sema_effects_leave_finally(void);
void sema_effects_enter_atomic(void);
void sema_effects_leave_atomic(void);
void sema_effects_suspension(const char *operation);
void sema_effects_atomic_restriction(const char *operation);
void sema_effects_native(Function *function);
void sema_effects_destroy(Class *owner, int collection, int exact);
void sema_effects_call(Expression *expression, Function *function, CallArgument *arguments);
void sema_effects_constructor_call(Expression *expression, Function *function, CallArgument *arguments);
void sema_effects_callable(Expression *expression, StructType *signature);
void sema_effects_task(Function *body);
void sema_effects_builtin_method(Expression *expression);
void expose_callback_receiver(Binding *receiver);
int sema_effects_exact_receiver(Expression *expression, Binding *receiver);
void sema_check_static_cycles(void);
int sema_program_dump(FILE *output, const char *entry_path);
void sema_effects_dump(FILE *output, Function *function);
void sema_effects_dump_calls(FILE *output, const char *indent, struct SuspensionCall *call);
int sema_effects_validate(Function *function);
Function *sema_effects_expression_target(Expression *expression);

void require_destination_type(Type expected, Type actual, int optional, const char *role);
CollectionShape collection_shape(int tag, Class *leaf);
typedef struct {
    Function *method;
    CollectionMember key, item;
    int map;
    Binding *array;
} IndexAccess;

IndexAccess resolve_index(Expression *e, int write);
void validate_structs(void);
void prepare_final_fields(Function *ctor);
void verify_final_fields(Binding *fields, Function *ctor);

#endif
