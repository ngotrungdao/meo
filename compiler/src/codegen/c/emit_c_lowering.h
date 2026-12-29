#ifndef MEO_EMIT_C_LOWERING_H
#define MEO_EMIT_C_LOWERING_H

#include "emit_c_callable.h"
#include "emit_c_dispatch.h"

typedef struct EmitReference {
    Function *target;
    struct EmitReference *next;
} EmitReference;

typedef struct EmitBody {
    Function *function;
    Statement *resource_body;
    long begin, end;
    unsigned features;
    struct EmitBody *next;
} EmitBody;

enum { USE_NATIVE_CONVERSION = 1, USE_TIMER = 2, USE_LIBRARY = 4, USE_READINESS = 8, USE_CALLBACKS = 16, USE_STREAM = 32, USE_REPLY = 64, USE_STRING_LIST_VIEW = 128 };

typedef struct EmitCContext {
    FILE *output;
    int temporary_id;
    unsigned features;
    EmitBody *bodies, *last_body;
    Function *pending;
    Function *current_function;
    Statement *current_statement;
    struct SuspensionNode *effect_functions;
    int check_restricted_calls;
    CallableWrapper *callable_wrappers;
    InterfaceCast *interface_casts;
    struct ExceptionContext *active_exception_context;
    unsigned catch_depth, finally_depth, atomic_depth;
    int static_initializer;
    struct EmitCDebug *debug;
    int source_debug_locals;
    int debug_tasks;
} EmitCContext;

/* LLDB enumerates every local before the adapter can filter it. Omit only
   compiler bookkeeping from Clang debug info, never a source binding,
   exception storage, receiver or ownership snapshot. */
static inline const char *emit_c_internal_local(const EmitCContext *ctx) {
    return ctx->source_debug_locals ? "__attribute__((nodebug)) " : "";
}

static inline void emit_c_use_helper(EmitCContext *ctx, NativeUse **uses, const char *symbol) {
    /* Static initializers live outside prunable function bodies. */
    NativeUse *use = allocate(sizeof(*use));
    *use = (NativeUse){ctx->static_initializer ? NULL : ctx->current_function, symbol, *uses};
    *uses = use;
}

int emit_c_forwards_string_views(Function *function);
void emit_c_reference(EmitCContext *ctx, Function *target);
void emit_c_edge(Function *caller, Function *target);

void emit_c_note_scoped_borrow(EmitCContext *ctx);
void emit_c_note_suspension(EmitCContext *ctx, const char *operation);
void emit_c_note_native(EmitCContext *ctx, Function *function);
int emit_c_exact_receiver(Expression *expression, Binding *receiver);
void emit_c_note_call(EmitCContext *ctx, Function *function, CallArgument *arguments, Expression *result);
void emit_c_note_callable_call(EmitCContext *ctx, StructType *signature, Expression *call);
void emit_c_note_task(EmitCContext *ctx, Function *body);
void emit_c_note_dispatch_target(Function *root, Function *target);

Value emit_c_lowering_temporary(EmitCContext *ctx, Value value);
int emit_c_lowering_nullable(Value value);
int emit_c_lowering_is_struct_this(Expression *expression);
const char *emit_c_lowering_struct_this_code(EmitCContext *ctx);
Value emit_c_lowering_lower(EmitCContext *ctx, Expression *e, Type expected);
Value emit_c_lower_reply(EmitCContext *ctx, Expression *e, Function *provider);
Value emit_c_lowering_expect(EmitCContext *ctx, Expression *e, Type type);
void emit_c_guard_weak(EmitCContext *ctx, const char *handle);
void emit_c_revalidate_collection(EmitCContext *ctx, const char *slot, const char *type, const char *handle);
void emit_c_lowering_track_weak(EmitCContext *ctx, const char *slot);
const char *emit_c_lowering_cleanup_mark(EmitCContext *ctx);
void emit_c_lowering_cleanup_to(EmitCContext *ctx, const char *name);
Value emit_c_lowering_text_temporary(EmitCContext *ctx, const char *code, const char *present);
Value emit_c_lowering_owned_result(EmitCContext *ctx, Value storage, const char *guard);
Value emit_c_lowering_weak_result_temporary(EmitCContext *ctx);
const char *emit_c_lowering_storage_code(Value value, Type type, int transfer);
Value emit_c_lowering_read_storage(EmitCContext *ctx, Type type, const char *code);
const char *emit_c_lowering_target_code(Value value);
const char *emit_c_lowering_strong_field_receiver(EmitCContext *ctx, Expression *base);
const char *emit_c_lowering_field_code(Expression *expression, const char *receiver);
const char *emit_c_lowering_callable_field_code(Expression *expression, const char *receiver);
const char *emit_c_lowering_list_storage_arguments(int list_type);
const char *emit_c_lowering_reference_type_name(Class *class_type, int list_type);
const char *emit_c_lowering_take_text(Value value);
const char *emit_c_lowering_arguments(EmitCContext *ctx, Expression *result, Expression *argument, Function *function,
                                     const char *arguments);
typedef struct NativeBorrow NativeBorrow;
Function *emit_c_resource_contract(EmitCContext *ctx, Function *release);
void emit_c_resource_owner(EmitCContext *ctx, Function *release, const char *owner, const char *local);
void emit_c_resource_factory(EmitCContext *ctx, Expression *factory, Function *opener,
                             const char *slot, Binding *field, const char *parent);
const char *emit_c_resource_callback(Function *release);
Function *emit_c_resource_callee(Expression *call);
void emit_c_resource_call(EmitCContext *ctx, Expression *call, Function *function,
                          Function *release, const char *owner);
const char *emit_c_resource_provider(Binding *field, const char *parent);
void emit_c_require_transferable_field(Binding *field);
Binding *emit_c_resource_field(EmitCContext *ctx, Expression *field,
                              const char **parent, const char **slot);
const char *emit_c_commit_native_transfer(EmitCContext *ctx, Expression *argument, Function *function,
                                          const char *call);
const char *emit_c_acquire_native_outputs(EmitCContext *ctx, Expression *argument, Function *function,
                                   NativeBorrow *borrows, const char *raw_result);
Value emit_c_value_argument(EmitCContext *ctx, Binding *parameter, Expression *input);
const char *emit_c_lowering_native_arguments(EmitCContext *ctx, Expression *result, Expression *argument, Function *function,
                                            const char *arguments, NativeBorrow **borrows, const char *factory_parent);
void emit_c_validate_native_borrows(EmitCContext *ctx, Expression *argument, Function *function,
                                    NativeBorrow *borrows);
void emit_c_validate_native_struct(EmitCContext *ctx, StructType *structure, const char *value);
const char *emit_c_guard_native_factory_result(EmitCContext *ctx, Expression *argument, Function *function,
                                        const char *result);
const char *emit_c_static_place(EmitCContext *ctx, Expression *e, Binding *field);
const char *emit_c_native_element(EmitCContext *ctx, Expression *index, Binding *field, int write);
const char *emit_c_lowering_struct_place(EmitCContext *ctx, Expression *expression, int receiver);
void emit_c_lowering_class_field_defaults(EmitCContext *ctx, Class *class_type, const char *object);
const char *emit_c_lowering_strong_collection_receiver(EmitCContext *ctx, Expression *expression,
                                                        Binding *binding);
const char *emit_c_lowering_acquire_weak(EmitCContext *ctx, Expression *e, Class *expected, int list_type);
const char *emit_c_lowering_constructor_arguments(EmitCContext *ctx, Class *class_type, int list,
                                                   Expression *argument);
void emit_c_lowering_call_constructor(EmitCContext *ctx, Function *constructor, const char *object,
                                       const char *arguments);
const char *emit_c_lowering_stage_object(EmitCContext *ctx, Class *class_type, const char **entry);
const char *emit_c_stage_child(EmitCContext *ctx, Class *type, int tag, const char **owner);
const char *emit_c_child_symbol(Class *type, int tag);

Value emit_c_lowering_map_operation(EmitCContext *ctx, Expression *e, Binding *binding,
                                    Expression *replacement, BuiltinMethod method);
void emit_c_stream_map_call(EmitCContext *ctx, Expression *e, BuiltinMethod method,
                            const char *map, const char *staged, const char *result, const char *present);
Value emit_c_lowering_stored_list(EmitCContext *ctx, Expression *e, Binding *binding,
                                  Expression *replacement, BuiltinMethod method);
Value emit_c_lowering_collection_operation(EmitCContext *ctx, Expression *e, Binding *binding, BuiltinMethod method);

#endif
