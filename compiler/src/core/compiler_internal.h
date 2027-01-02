#ifndef MEO_INTERNAL_H
#define MEO_INTERNAL_H

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../types/name_visibility.h"

typedef enum { END, NAME, NUMBER, STRING, CHARACTER, TEMPLATE, SYMBOL } Kind;
typedef struct Module Module;
typedef struct SourceUnit SourceUnit;
struct MeoSource;
typedef struct GenericTypeUse GenericTypeUse;
/* File identity is invocation-local. Offsets include any UTF-8 BOM and
   exclude the terminating NUL. A null file denotes no source origin. */
typedef struct SourceFile SourceFile;
typedef struct {
    SourceFile *file;
    size_t begin, end;
} SourceRange;
typedef struct SourceComment {
    SourceRange range;
    struct SourceComment *next;
} SourceComment;
struct SourceFile {
    const char *path, *text;
    size_t length, line_count;
    size_t *lines;
    SourceComment *comments, *last_comment;
    SourceFile *next;
};
typedef enum { SOURCE_UTF8, SOURCE_UTF16, SOURCE_UTF32, SOURCE_DISPLAY } SourceEncoding;
typedef struct { size_t line, column; } SourcePosition;
SourceFile *source_register(const char *path, const char *text);
int source_position(const SourceFile *, size_t offset, SourceEncoding, SourcePosition *);
int source_offset(const SourceFile *, SourcePosition, SourceEncoding, size_t *);
void source_comment(SourceRange);
typedef struct {
    Kind kind;
    const char *text;
    int line;
    const char *path;
    SourceUnit *unit;
    Module *qualified;
    GenericTypeUse *generic_type;
    SourceRange range;
    int final_decl;
    char written_role;
} Token;
typedef struct ImportSelection {
    Token name;
    struct ImportSelection *next;
} ImportSelection;
typedef struct ModuleImport {
    Token name;
    Module *module;
    const char *qualifier;
    ImportSelection *selections;
    struct ModuleImport *next;
    int explicit_alias;
} ModuleImport;
typedef struct FieldWrite {
    struct Expression *target;
    struct FieldWrite *next;
} FieldWrite;

struct Module {
    FieldWrite *field_writes;
    const char *name;
    Token first_use;
    const void *package;
    const void *standard_source;
    int default_provider, standard_provider;
    const char *native_source, *ready_provider;
    Token ready_origin;
    const char *ready_begin, *ready_end;
    int ready_end_line;
    struct NativeUse *ready_uses;
    unsigned scope_id;
    int loaded, resolved, installed, native_used;
    struct Function *raise_error;
    Module *next;
};
struct SourceUnit {
    const char *path;
    const void *package;
    Module *module;
    ModuleImport *imports;
    SourceUnit *next;
    SourceFile *file;
};
typedef struct TypeParameter TypeParameter;
typedef struct TypeArgument TypeArgument;
typedef struct TypePattern TypePattern;
typedef struct StructType StructType;
int same_collection_referent(Token left, Token right);
typedef struct {
    const char *rest;
    Token token;
    int line;
    const char *path;
    SourceUnit *unit;
    TypeParameter *type_parameters;
    TypeArgument *type_arguments;
    unsigned interpolation_depth, type_depth;
    unsigned generic_inference_count;
    unsigned unsafe_depth;
    int generic_class_body;
    int generic_signature_probe;
    int static_map_root;
    SourceFile *file;
    const char *base;
    size_t base_offset, previous_end;
    void *lexical_boundary; /* Transient header lookahead; never suppresses allocation failures. */
} Parser;
typedef int Type;
enum {
    INVALID, VOID, INTEGER, TYPE_INT8, TYPE_INT16, TYPE_INT32, TYPE_UINT8, TYPE_UINT16, TYPE_UINT32, TYPE_UINT64, FLOAT, FLOAT32, BOOL, TEXT,
    NULL_INTEGER, NULL_INT8, NULL_INT16, NULL_INT32, NULL_UINT8, NULL_UINT16, NULL_UINT32, NULL_UINT64,
    NULL_FLOAT, NULL_FLOAT32, NULL_BOOL, NULL_TEXT,
    CHAR4, NULL_CHAR4,
    OBJECT, WEAK, EMBEDDED, NATIVE_PTR, CSTRING, NATIVE_BUFFER_ARG, NATIVE_CONST_BUFFER_ARG,
    C_CALLBACK_INT64, C_CALLBACK_DONE,
    C_INT, C_SIZE_T, C_LONG, C_UNSIGNED_LONG, C_PTRDIFF_T, C_INTPTR_T, C_UINTPTR_T,
    C_CHAR, C_SIGNED_CHAR, C_UNSIGNED_CHAR, C_SHORT, C_UNSIGNED_SHORT, C_UNSIGNED_INT,
    C_LONG_LONG, C_UNSIGNED_LONG_LONG,
    C_INTMAX_T, C_UINTMAX_T,
    NATIVE_RESOURCE_ARG, NATIVE_CONST_PTR, C_REPLY, NATIVE_BYTE_ARRAY_ARG, NATIVE_CONST_BYTE_ARRAY_ARG,
    NATIVE_INT32_ARRAY_ARG, NATIVE_CONST_INT32_ARRAY_ARG,
    NATIVE_INT64_ARRAY_ARG, NATIVE_CONST_INT64_ARRAY_ARG,
    NATIVE_INT8_ARRAY_ARG, NATIVE_CONST_INT8_ARRAY_ARG,
    NATIVE_INT16_ARRAY_ARG, NATIVE_CONST_INT16_ARRAY_ARG,
    NATIVE_UINT16_ARRAY_ARG, NATIVE_CONST_UINT16_ARRAY_ARG,
    NATIVE_UINT32_ARRAY_ARG, NATIVE_CONST_UINT32_ARRAY_ARG,
    NATIVE_UINT64_ARRAY_ARG, NATIVE_CONST_UINT64_ARRAY_ARG,
    NATIVE_FLOAT64_ARRAY_ARG, NATIVE_CONST_FLOAT64_ARRAY_ARG,
    NATIVE_FLOAT32_ARRAY_ARG, NATIVE_CONST_FLOAT32_ARRAY_ARG,
    NATIVE_CHAR4_ARRAY_ARG, NATIVE_CONST_CHAR4_ARRAY_ARG,
    NATIVE_BOOL_ARRAY_ARG, NATIVE_CONST_BOOL_ARRAY_ARG,
    NATIVE_C_ARRAY_BASE,
    FIRST_STRUCT = NATIVE_C_ARRAY_BASE + 2 * (C_UINTMAX_T - C_INT + 1)
};
/* Array kinds are paired mutable/const. Alias and bool kinds require staged
   conversion because their C element types need not match List storage. */
static inline Type native_array_kind(Type element, int is_const) {
    Type kind;
    if (element >= C_INT && element <= C_UINTMAX_T)
        return NATIVE_C_ARRAY_BASE + 2 * (element - C_INT) + !!is_const;
    switch (element) {
    case INTEGER: kind = NATIVE_INT64_ARRAY_ARG; break;
    case TYPE_INT8: kind = NATIVE_INT8_ARRAY_ARG; break;
    case TYPE_INT16: kind = NATIVE_INT16_ARRAY_ARG; break;
    case TYPE_INT32: kind = NATIVE_INT32_ARRAY_ARG; break;
    case TYPE_UINT8: kind = NATIVE_BYTE_ARRAY_ARG; break;
    case TYPE_UINT16: kind = NATIVE_UINT16_ARRAY_ARG; break;
    case TYPE_UINT32: kind = NATIVE_UINT32_ARRAY_ARG; break;
    case TYPE_UINT64: kind = NATIVE_UINT64_ARRAY_ARG; break;
    case FLOAT: kind = NATIVE_FLOAT64_ARRAY_ARG; break;
    case FLOAT32: kind = NATIVE_FLOAT32_ARRAY_ARG; break;
    case CHAR4: kind = NATIVE_CHAR4_ARRAY_ARG; break;
    case BOOL: kind = NATIVE_BOOL_ARRAY_ARG; break;
    default: return INVALID;
    }
    return kind + !!is_const;
}
static inline Type native_array_element(Type kind) {
    if (kind < NATIVE_BYTE_ARRAY_ARG || kind >= FIRST_STRUCT)
        return INVALID;
    if (kind >= NATIVE_C_ARRAY_BASE)
        return C_INT + (kind - NATIVE_C_ARRAY_BASE) / 2;
    switch (NATIVE_BYTE_ARRAY_ARG + ((kind - NATIVE_BYTE_ARRAY_ARG) & ~1)) {
    case NATIVE_BYTE_ARRAY_ARG: return TYPE_UINT8;
    case NATIVE_INT32_ARRAY_ARG: return TYPE_INT32;
    case NATIVE_INT64_ARRAY_ARG: return INTEGER;
    case NATIVE_INT8_ARRAY_ARG: return TYPE_INT8;
    case NATIVE_INT16_ARRAY_ARG: return TYPE_INT16;
    case NATIVE_UINT16_ARRAY_ARG: return TYPE_UINT16;
    case NATIVE_UINT32_ARRAY_ARG: return TYPE_UINT32;
    case NATIVE_UINT64_ARRAY_ARG: return TYPE_UINT64;
    case NATIVE_FLOAT64_ARRAY_ARG: return FLOAT;
    case NATIVE_FLOAT32_ARRAY_ARG: return FLOAT32;
    case NATIVE_CHAR4_ARRAY_ARG: return CHAR4;
    case NATIVE_BOOL_ARRAY_ARG: return BOOL;
    default: return INVALID;
    }
}
static inline int native_unsigned_integer_type(Type type) {
    return type == C_SIZE_T || type == C_UNSIGNED_LONG || type == C_UINTPTR_T ||
           type == C_UNSIGNED_CHAR || type == C_UNSIGNED_SHORT || type == C_UNSIGNED_INT ||
           type == C_UNSIGNED_LONG_LONG || type == C_UINTMAX_T;
}

static inline int is_native_pointer(Type type) {
    return type == NATIVE_PTR || type == NATIVE_CONST_PTR;
}
static inline int is_integer_type(Type type) {
    return type >= INTEGER && type <= TYPE_UINT64;
}
typedef struct { unsigned width; int sign; uint64_t mask; } BitLayout;
static inline BitLayout integer_layout(Type type) {
    static const BitLayout layouts[] = {
        [INTEGER] = {64, 1, UINT64_MAX},
        [TYPE_INT8] = {8, 1, UINT8_MAX}, [TYPE_UINT8] = {8, 0, UINT8_MAX},
        [TYPE_INT16] = {16, 1, UINT16_MAX}, [TYPE_UINT16] = {16, 0, UINT16_MAX},
        [TYPE_INT32] = {32, 1, UINT32_MAX}, [TYPE_UINT32] = {32, 0, UINT32_MAX},
        [TYPE_UINT64] = {64, 0, UINT64_MAX}
    };
    return layouts[type];
}
static inline uint64_t integer_maximum(Type type) {
    BitLayout layout = integer_layout(type);
    return layout.mask >> layout.sign;
}
static inline int is_float_type(Type type) {
    return type == FLOAT || type == FLOAT32;
}
static inline int is_numeric_type(Type type) {
    return is_integer_type(type) || is_float_type(type);
}
static inline int is_primitive_scalar(Type type) {
    return is_numeric_type(type) || type == CHAR4 || type == BOOL;
}
struct TypeArgument {
    Type type;
    TypeArgument *next;
    struct Class *class_type;
    Token unresolved_name;
    int list_type; /* Only a weak iterable source can carry a collection tag. */
};
/* Specialization keys are invariant, including a collection's leaf class. */
static inline int same_signature_type(Type a, struct Class *a_class, Type b, struct Class *b_class) {
    return a == b && (a != WEAK || a_class == b_class);
}
static inline int same_reference_shape(struct Class *a, int a_tag, struct Class *b, int b_tag) {
    return a_tag == b_tag && a == b;
}
static inline int argument_matches(const TypeArgument *slot, Type type, struct Class *leaf, int tag) {
    return slot->type == type && same_reference_shape(slot->class_type, slot->list_type, leaf, tag);
}
int generic_type_parts(Type type, struct Class *class_type, Token *name, TypeArgument **arguments);
struct TypePattern {
    Token name;
    unsigned parameter;
    TypeArgument *owner_argument;
    int nullable, ownership;
    TypePattern *arguments, *next;
};
/* INVALID means unresolved. Only byteLength has no package declaration. */
typedef struct {
    struct Function *declaration;
    Type result, receiver;
} ResolvedDefaultCall;
typedef struct CallableParameter {
    Type type;
    Token class_name;
    struct Class *class_type;
    struct CallableParameter *next;
} CallableParameter;
#include "types/type_storage.h"
typedef enum {
    RT_NONE, RT_NATIVE_BUFFER, RT_NATIVE_RESOURCE,
    RT_NATIVE_VIEW, RT_NATIVE_CALLBACK
} RuntimeType;
typedef enum { READY_OPEN, READY_OPEN_WAIT, READY_DERIVE, READY_QUERY, READY_CLOSE,
               READY_READ, READY_WRITE } ReadyShape;
typedef struct ReadyParameter {
    Type type;
    struct ReadyParameter *next;
} ReadyParameter;
typedef struct ReadyOp {
    ReadyParameter *parameters;
    unsigned typed, arity;
    Module *module;
    RuntimeType receiver, creates;
    ReadyShape shape;
    Token declaration;
    const char *name, *symbol;
    struct ReadyOp *next;
} ReadyOp;
static inline int ready_waits(const ReadyOp *op) {
    return op->shape == READY_OPEN_WAIT || op->shape == READY_DERIVE ||
           op->shape == READY_READ || op->shape == READY_WRITE;
}
int ready_declares(Module *module, const char *symbol);
int ready_owner(RuntimeType type);
ReadyOp *ready_operation(Module *module, RuntimeType receiver, const char *name);
/* Negative tags identify interned maps and sets. */
typedef struct MapType {
    int id;
    /* A void value denotes a key-only Set. Map values cannot be void. */
    Type key, value;
    int key_collection, value_collection;
    RuntimeType stream_value;
    Token declaration;
    Token key_referent_name;
    struct Class *key_referent;
    Token referent_name;
    struct Class *referent;
    struct MapType *next;
} MapType;
int intern_map_type(MapType spec);
MapType *map_type(int id);
/* Built-in operations on a resolved reference. If both identities are absent, leave
   user-defined protocol to class lookup. Capabilities never grant ownership
   or bypass the access, lifetime and effect checks for a particular use. */
typedef enum { REF_UNTAGGED, REF_LIST, REF_MAP, REF_SET, REF_RUNTIME } ReferenceKind;
enum { REF_INDEX_READ = 1, REF_INDEX_WRITE = 2, REF_ITERATE = 4, REF_RESOURCE_FIELD = 8 };
typedef struct {
    ReferenceKind kind;
    const char *name;
    unsigned capabilities;
    const MapType *map;
} ReferenceTraits;
ReferenceTraits reference_traits(int tag, RuntimeType runtime);
int map_key_supported(Type type);
typedef enum {
    LITERAL, VARIABLE, CALL, NEGATE, BINARY, FIELD, NEW_OBJECT, INDEX, METHOD, SWITCH_EXPRESSION,
    LAMBDA, CAST, TYPE_TEST, TRANSFER, AWAIT, LOGICAL_NOT, PROJECT_WEAK
} ExpressionKind;
typedef enum { SWITCH_CONSTANT, SWITCH_NULL, SWITCH_TYPE, SWITCH_DEFAULT } SwitchPatternKind;
typedef struct SwitchPattern {
    SwitchPatternKind kind;
    struct Expression *constant;
    Token type_name, binding;
} SwitchPattern;
typedef struct SwitchArm {
    SwitchPattern *pattern;
    int exhaustive; /* Coverage of the complete switch, stored on the first arm. */
    struct Statement *body;
    struct Expression *result;
    struct SwitchArm *next;
} SwitchArm;
typedef enum {
    NATIVE_NO_CONVERSION, NATIVE_BUFFER_READ, NATIVE_BUFFER_WRITE, NATIVE_BOUNDED_COPY
} NativeConversion;

typedef struct Expression {
    ExpressionKind kind;
    Token token;
    struct Expression *left, *right, *arguments, *next;
    const char *argument_label;
    const Token *argument_label_token;
    const char *interpolation_end;
    int template_literal;
    struct Function *template_formatter;
    ReadyOp *ready_initializer;
    SwitchArm *switch_arms;
    TypeArgument *type_arguments;
    struct Function *specialization;
    struct Function *lambda;
    int weak_access;
    int readonly_argument;
    int cast_nullable;
    int text_concatenation;
    int reply_field; /* Verified scalar observation (1) or staged method write (2). */
    int coalesce_throw_line; /* Zero for an ordinary fallback. */
    int iterator_check;
    struct Class *iterator_cursor; /* Exact receiver of a generated step. */
    int indexed_write;
    int list_type;
    RuntimeType runtime_type;
    int unsafe_context;
    struct Function *callable_target;
    /* Result capability of this resolved use, independent of its spelling.
       Recomputed by discovery; never retained beyond the invocation. */
    unsigned ownership;
    /* Resolved declaration identities for post-dispatch lifetime analysis. */
    const void *lifetime_id;
    struct Class *lifetime_class;
    int lifetime_embedded;
    struct SuspensionCall *call_result;
    int final_init, final_read;
    struct Binding *static_access;
    struct Function *direct_call;
    int base_call;
    int exact_receiver;
    struct ConditionCache *condition_cache;
    struct Binding *resource_argument; /* Reuse staged field through native copyback. */
    struct Binding *resource_parameter; /* Resolved resource or native argument contract. */
    ResolvedDefaultCall resolved_default;
    NativeConversion conversion;
    Module *conversion_provider;
    SourceRange range;
} Expression;
/* Opaque identity within one compilation. Points into the concrete AST,
   never at a name string or a pass-local lookup result. */
typedef const void *BindingId;

/* Additional proven views belong only to effective reads. */
typedef struct TypeView {
    struct Class *type;
    const struct TypeView *next;
} TypeView;

typedef struct Binding {
    BindingId id;
    const TypeView *other_views;
    const char *name;
    Token declaration;
    Type type;
    struct Binding *next, *next_declared;
    struct Class *class_type;
    struct Class *declaring_class;
    Token class_name;
    StructType *callable_signature;
    struct Expression *initializer;
    int list_type;
    RuntimeType runtime_type;
    int protected_member;
    int named_parameter;
    int exception_value;
    int exception_frame_storage;
    int static_member;
    int closure_owner, captured_snapshot, owned_here;
    struct Statement *local_owner;
    struct InitNode *init_node;
    /* Export-only ABI annotation: 1 copy-in, 2 copy-in/out. */
    int library_struct_pointer;
    /* Export-only pointer/length input backed by a Meo List<T> parameter. */
    int library_array;
    int native_pointer;
    /* Explicitly erased typed C pointer, 1 mutable / 2 const. */
    int native_erased_pointer;
    int native_owned_out;
    /* 1: every return; 2: result-predicate-controlled registration. */
    int native_owned_out_conditional;
    /* Owned-output predicate codes match native_take_policy. */
    int native_owned_out_policy;
    /* Binding-author ownership contract. 1: raw _Bool true, 2: raw _Bool
       false, 3: every return (void or raw _Bool), 4: NULL pointer,
       5: non-NULL pointer, 6: integer zero, 7: integer nonzero,
       8: integer equal to literal, 9: integer not equal to literal. */
    int native_take_policy;
    /* Status release consumes its handle on every return; nonzero is failure. */
    int native_release_nonzero;
    uint64_t native_take_magnitude;
    int native_take_negative;
    int native_struct_array;
    /* Parenthesized replies own an ordered list of typed input slots.
       The original two-type spelling keeps its exact provider constraint. */
    Type reply_input, reply_output;
    struct Binding *reply_inputs, *reply_result;
    SourceRange *reply_span;
    unsigned reply_id;
    unsigned reply_bytes, reply_entries; /* Zero uses the original copy limits. */
    int native_string_depth; /* -1: cstring vector; positive: UTF-8 view dimensions */
    int native_nullable;
    struct Binding *borrow_root; /* Scope-local identity for alias checks. */
    enum { BUFFER_LOCAL, BUFFER_READ, BUFFER_MUT } buffer_mode;
    int native_resource_const;
    Type native_resource_pointee;
    struct Function *native_resource_release;
    enum { RESOURCE_LOCAL, RESOURCE_READ, RESOURCE_MUT } resource_mode;
    Token native_resource_contract;
    Token resource_dependency;
    struct Binding *resource_provider;
    /* Codegen-only resource field place; NULL for an ordinary local. */
    const char *native_resource_code;
    const char *native_resource_parent, *native_resource_slot;
    Type native_field_type;
    size_t native_field_count; /* Inline scalar array, zero for ordinary fields. */
    const char *native_field_name;
    unsigned type_parameter, iterable_items[2];
    TypePattern *type_pattern;
    Token *final_site, *final_bound;
} Binding;

static inline int resource_borrowed(const Binding *b) {
    return b && b->runtime_type == RT_NATIVE_RESOURCE &&
           (b->resource_mode == RESOURCE_READ || b->resource_mode == RESOURCE_MUT);
}

/* Borrowing preserves the original binding, even when native calls use
   the checked target pointer. Only the owner may replace or move it. */
static inline int resource_owner(const Binding *b) {
    return b && b->runtime_type == RT_NATIVE_RESOURCE && b->type == OBJECT &&
           b->resource_mode == RESOURCE_LOCAL;
}

static inline int resource_accessible(const Binding *b) {
    return resource_owner(b) || resource_borrowed(b);
}
struct StructType {
    struct Specialization *generic_instance;
    TypeArgument *endpoint_message;
    Type receive_result; /* Receiver<T> -> immutable local result */
    Type receive_payload;
    int sender;
    Token name;
    Token external_use;
    Type type;
    int defined, ordered;
    int managed;
    int native_struct;
    const char *native_alias; /* Exact C type spelling, or NULL for the local tag. */
    /* Explicit extern "C" struct Tag;: declared, but never a value/layout. */
    int native_opaque;
    int native_array_fields, reply_checked;
    unsigned reply_text_fields; /* Validated flat UTF-8 views per copied record. */
    /* Retain value uses parsed before a later opaque declaration. */
    Token value_use;
    int exception_type;
    Token catch_use;
    int enum_type, flags_type;
    int operation_result; /* Returned by an ordinary top-level function. */
    int boundary_record; /* A source record, distinct from native and compiler-defined types. */
    int channel_payload; /* Visiting (-1) or validated height of a channel payload. */
    int library_depth; /* Export dependencies include collection elements, unlike native layout. */
    int enum_backing;
    uint64_t flags_mask;
    int callable_type;
    Type callable_result;
    Token callable_result_class_name;
    struct Class *callable_result_class;
    CallableParameter *callable_parameters;
    Token generic_value_use, message_use, unmanaged_use, hashable_use;
    int contains_native_pointer;
    int exported;
    Module *module;
    Binding *fields;
    Binding *message_field;
    struct EnumMember *enum_members;
    struct EnumMember *flags_none, *flags_all;
    struct Function *methods; /* Enum methods only. */
    struct StructType *next;
    struct StructType *layout_next;
};
typedef enum {
    ENUM_I8, ENUM_I16, ENUM_I32, ENUM_I64,
    ENUM_U8, ENUM_U16, ENUM_U32, ENUM_U64
} EnumBacking;
typedef struct EnumMember {
    Token name;
    uint64_t value;
    struct EnumMember *next;
} EnumMember;
typedef struct InterfaceLink {
    Token name;
    struct Class *type;
    struct InterfaceLink *next;
} InterfaceLink;
typedef struct Class {
    Token name;
    Token base_name, iterator_name;
    int cursor_effect; /* Rechecked once all dispatch targets are present. */
    int snapshot_proof; /* Per concrete cursor, after discovery. */
    int indexed;
    struct Class *base;
    int ordered;
    int finite_children; /* A finite tree can satisfy all mandatory child slots. */
    int abstract_class, interface_type, noncopyable;
    int generated_closure;
    int copy_depth; /* 0 unchecked, -1 visiting, positive verified ownership depth */
    Type task_result;
    Type channel_message;
    int isolate;
    struct Specialization *generic_instance;
    int exported;
    InterfaceLink *interfaces;
    Binding *fields;
    Binding *static_fields;
    struct Function *methods;
    struct Function *constructor;
    struct Class *next;
} Class;
typedef enum {
    DECLARE, ASSIGN, RETURN, INVOKE, IF, WHILE, FOR_IN, BREAK, CONTINUE, BLOCK, SWITCH,
    OWN, OBSERVE, SUPER, TRY, THROW, RETHROW
} StatementKind;
typedef struct CatchClause {
    Token type_name, binding;
    int catch_all;
    struct Statement *body;
    struct CatchClause *next;
} CatchClause;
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

/* Selected before lowering. Only type metadata survives discovery.
   Weak and embedded storage both produce weak loop bindings. */
typedef struct {
    StructType *enumeration;
    MapType *map; /* Includes sets. */
    int collection;
    unsigned count;
    CollectionMember items[2];
} Iteration;

typedef struct Statement {
    StatementKind kind;
    Token *loop_label; /* Shared by the loop and its resolved named jumps. */
    Token token;
    Type type;
    Expression *value;
    Expression *destination;
    int assign_if_absent;
    Token class_name, constructor;
    int copy_constructor;
    Expression *copy_fallback;
    Token iteration_value, iteration_class;
    int iteration_collection;
    Type iteration_type;
    const Iteration *iteration;
    enum { ITERATION_NONE, ITERATION_SOURCE, ITERATION_PAIRED } iterator_source;
    const char *snapshot_source; /* Hidden weak slot for a proven snapshot cursor. */
    int list_type, list_constructor;
    RuntimeType runtime_type, runtime_constructor;
    int unsafe_block;
    int atomic_block;
    int exception_frame_storage;
    struct Statement *body, *alternative, *next;
    SwitchArm *switch_arms;
    CatchClause *catches;
    struct Statement *finally_body;
    struct SuspensionCall *effect_calls;
    Class *local_class;
    Class *resource_class;
    ReadyOp *ready_factory; /* Resolved in the concrete body before lowering. */
    int owner_exposed, callback_exposed;
    SourceRange range;
    Token *final_site;
} Statement;
typedef struct FinalValue {
    Type type;
    uint64_t bits;
    double real;
    Expression *literal;
} FinalValue;
/* In receiver order, with inherited implementations retained for each
   concrete interface receiver. The effect graph may deduplicate methods. */
typedef struct DispatchCase {
    Class *receiver;
    struct Function *method;
    struct DispatchCase *next;
} DispatchCase;

typedef struct Function {
    Token name;
    Type type;
    Token result_class_name;
    Class *result_class;
    /* Explicit internal NativeResource return contract, naming its release. */
    Token native_result_release;
    struct Function *result_release;
    const char *scoped_borrow; /* Diagnostic kind for non-suspending calls. */
    Binding *parameters;
    Statement *body;
    Class *owner;
    StructType *struct_owner;
    int protected_member;
    int declares_virtual;
    int declares_override;
    int abstract_method;
    int static_method;
    int closure_invoke;
    int task_body;
    int isolate_body;
    Class *closure_type;
    /* Access follows the enclosing declaration, independent of the generated receiver. */
    Class *lexical_class;
    StructType *lexical_struct;
    StructType *closure_signature;
    Binding *captures;
    int exported;
    int external, linked_external, unit_import;
    const char *native_alias; /* Explicit C symbol, independent of the local token. */
    int atomic_safe;
    Binding *reply_sink;
    struct Function *next_reply_handler;
    unsigned reply_roots, reply_verified;
    int reply_loop, reply_helper;
    enum { REPLY_NONE, REPLY_ROOT, REPLY_VISITING, REPLY_VERIFIED } reply_state;
    int c_export;
    int stream_wait, reachable;
    struct Function *pending;
    struct EmitReference *references;
    int generic_template;
    Type external_result;
    /* 1: borrowed mutable scalar pointer result; 2: borrowed const pointer. */
    int external_borrowed_result;
    /* Owned scalar or native struct pointers may only be acquired by NativeResource. */
    int external_owned_result;
    int external_erased_result;
    int native_release_thunk;
    int native_async_thunk;
    int external_called;
    struct Specialization *generic_instance;
    struct Function *generic_origin;
    struct GenericImplementation *implementations;
    struct Function *virtual_root;
    DispatchCase *dispatch_cases;
    struct Function *next_constructor;
    struct SuspensionNode *suspension;
    struct ReturnLifetime *return_lifetime;
    struct InitNode *init_node;
    struct Function *next;
    struct Function *next_in_bucket;
    Token *module_final;
    int final_state;
    struct FinalValue *constant;
} Function;

/* Each cache has one result kind. The key is the declaration and
   its ordered type arguments, independent of the inference path. */
typedef struct Specialization {
    Token name;
    SourceRange first_use;
    TypeArgument *arguments;
    union {
        Function *function;
        Class *class_type;
        StructType *structure;
    } result;
    unsigned id;
    struct Specialization *parent, *next;
} Specialization;

Specialization *set_specialization_context(Specialization *entry);

/* Sema validates the complete registration signature for this marker. */
static inline int reply_provider(Function *function) {
    if (!function->external) return 0;
    for (Binding *p = function->parameters; p; p = p->next)
        if (p->type == C_REPLY) return 1;
    return 0;
}

static inline Binding *reply_parameter(Function *fn) {
    Binding *p = fn->parameters;
    while (p && p->type != C_REPLY) p = p->next;
    return p;
}

static inline int callback_start(Function *function) {
    return function->external && function->parameters && function->parameters->type == C_CALLBACK_INT64;
}
Module *first_module(void);
typedef struct GenericSignature {
    Function function;
    unsigned type_count, result_parameter;
    int numeric_result_parameter;
    TypePattern *result_pattern;
} GenericSignature;
typedef enum {
    GENERIC_CONSTRAINTS_INCOMPATIBLE,
    GENERIC_CONSTRAINTS_COMPATIBLE,
    GENERIC_CONSTRAINTS_UNKNOWN
} GenericConstraintRelation;
typedef struct {
    const char *code;
    Type type;
    const char *present;
    int owned;
    int known_present;
} Value;

Class *access_class(void);
StructType *access_struct(void);
/* Pure access decision: 0 allowed, 1 private, 2 protected. */
int member_access_reason(Class *owner, StructType *structure, const char *name, int restricted);
int protected_receiver_accessible(Class *declaring, Class *receiver);
Class *receiver_access_class(Binding *receiver);
int receiver_allows_methods(const Binding *receiver);
Class *base_method_scope(Binding *receiver);
int base_method_callable(Function *method);

void fail(const char *format, ...);
void fatal_error(const char *format, ...);
void locate(Token token);
void *allocate(size_t bytes);
int equal(const char *a, const char *b);

Module *module_named(Token name);
Module *module_import(Token name);
Module *module_builtin(Token name);
extern const char native_conversion_policy[];
NativeConversion native_conversion_name(const char *name);
NativeConversion resolve_native_conversion(Expression *e, RuntimeType runtime, Type type);
Module *module_standard(Token name, int legacy);
RuntimeType runtime_type_named(const char *name, Module *module);
ReferenceTraits runtime_traits(RuntimeType type);
Module *imported_module(SourceUnit *unit, const char *name);
Module *resolve_import_qualifier(SourceUnit *unit, Token qualifier);
Module *selective_module(SourceUnit *unit, const char *name);
Module *token_module(Token token);
static inline const char *native_symbol(const Function *fn) {
    return fn->native_alias ? fn->native_alias : fn->name.text;
}
static inline const char *native_tag(const StructType *s) {
    if (!s->native_alias) return s->name.text;
    return !strncmp(s->native_alias, "struct ", 7) ? s->native_alias + 7 : NULL;
}
static inline int string_sink_result(Function *fn) {
    return fn->external && fn->external_result == TEXT;
}
static inline int source_external(Function *fn) {
    Module *m = token_module(fn->name);
    return fn->external && !fn->linked_external && m && m->native_source;
}
/* Resolve import aliases before comparing names. The canonical module
   already includes package identity. Overloads and generic instances
   further discriminate this key by arity and invariant arguments. */
typedef struct {
    Module *module;
    const char *name;
} DeclarationName;
static inline DeclarationName declaration_name(Token token) {
    return (DeclarationName){token_module(token), token.text};
}
static inline int same_name_key(DeclarationName a, DeclarationName b) {
    return a.module == b.module && equal(a.name, b.name);
}
static inline int same_declaration_name(Token a, Token b) {
    return same_name_key(declaration_name(a), declaration_name(b));
}
void require_visible(Token use, int exported);

int valid_utf8(const unsigned char *s);
void advance(Parser *p);
Expression *parse_expression(Parser *p, int minimum, int depth);
void parse_program(Parser *p);

Type type_of(const char *text);
const char *type_name(Type type);
const char *reference_type_name(Class *leaf, int tag);
StructType *find_struct(Token name);
StructType *struct_for_type(Type type);
void validate_message_argument(Type type, Token use);
void validate_generic_layout(StructType *structure);
void validate_generic_value_storage(StructType *structure, Token use);
StructType *intern_struct(Token name);
EnumMember *find_enum_member(StructType *enumeration, const char *name);
Type nullable_type(Type type);
StructType *nullable_structure(Type type);
static inline int field_value_candidate(Type base) {
    return is_primitive_scalar(base) || base == TEXT || base >= FIRST_STRUCT;
}
Type base_value_type(Type type);
static inline int snapshot_value(Type type) {
    Type base = base_value_type(type);
    return base == TEXT || is_primitive_scalar(base);
}
int has_nullable_storage(Type type);
Binding *lookup_binding(Expression *e);
Binding *find_local(const char *name);
Binding *find_local_declaration(BindingId id);
void bind_declaration(Statement *s, Type type, Class *owner);
void bind_token(const Token *declaration, Type type);
void bind_receiver(Function *function, Type type);
/* A snapshot is a cheap value. Empty means no facts, not a dead path. */
typedef struct FlowState {
    const struct FlowEntry *head;
} FlowState;

typedef enum {
    FLOW_NORMAL, FLOW_BREAK, FLOW_CONTINUE, FLOW_RETURN, FLOW_THROW, FLOW_EXIT_COUNT
} FlowExit;
/* Bit set of exits reachable from a statement sequence. */
typedef unsigned FlowRoutes;
#define FLOW_ROUTE(kind) (1u << (kind))
#define FLOW_NEXT FLOW_ROUTE(FLOW_NORMAL)

typedef struct FlowBranch {
    FlowState entry, alternative, then_exit;
    int yes_impossible, no_impossible;
    int entry_live, then_live;
} FlowBranch;

/* Enumerate all known receiver/argument targets. A false result
   invalidates the proof even after partial enumeration. */
typedef int (*ResourceTarget)(void *, Function *, const char *);
typedef int (*ResourceTargets)(Expression *, Expression *, Function *, ResourceTarget, void *);
void check_resource_flow(Function *function, Statement *body, ResourceTargets targets);
int sema_resource_targets(Expression *call, Expression *arg, Function *indirect,
                            ResourceTarget visit, void *context);
void sema_check_resource_flows(void);
void sema_effects_reset(void);
typedef void (*DispatchRootVisitor)(Function *root, void *data);
void visit_dispatch_roots(DispatchRootVisitor visit, void *data);
int reply_map_shape(MapType *map, int provider);
int reply_row_shape(int tag);
int callable_create_syntax(Expression *e);
Binding *callable_create_candidate(Expression *e);
typedef enum { POINTER_COPY_NONE, POINTER_COPY_TO_BUFFER, POINTER_COPY_FROM_BUFFER } PointerCopy;
PointerCopy pointer_copy_operation(Type receiver, const char *name);

void sema_effects_check(void);
void check_return_lifetime(Function *function);
int sema_reads_only(Function *function);
int sema_program_dump(FILE *output, const char *entry_path);

void flow_invalidate_receiver(void);
int flow_live_receiver(Expression *receiver);
int flow_receiver_boundary(Expression *e);
Binding *flow_read(Binding *declared);
int binding_assignable(Binding *source, Class *expected);
int flow_present(Binding *binding);
int receive_member_available(StructType *result, const char *name, Binding *binding);
void require_received(Expression *field);
void require_argument_role(Expression *arg, Binding *source, unsigned role);
void flow_local_initializer(Binding *dest, Expression *value);
void flow_stored(Statement *statement);
FlowState flow_snapshot(void);
void flow_end_scope(FlowState entry);
void flow_pop_locals(Binding *outer);
int short_circuit(Expression *e);
Expression *boolean_operand(Expression *e, int *invert);
FlowState flow_begin_rhs(Expression *e);
void flow_restore(FlowState state);
typedef struct {
    FlowState body, after, cleanup;
    struct HandlerEntry *handlers;
    FlowRoutes routes;
    int after_live;
} FlowPlan;
FlowPlan flow_plan_control(Statement *statement);
FlowRoutes flow_finish_control(FlowPlan plan);
void flow_enter_region(FlowState entry);
void flow_enter_handler(FlowPlan plan, CatchClause *clause);
FlowBranch flow_begin_if(Expression *condition);
void flow_begin_else(FlowBranch *branch);
FlowRoutes flow_end_if(FlowBranch branch, FlowRoutes yes, FlowRoutes no);
FlowRoutes flow_append(FlowRoutes before, StatementKind kind, FlowRoutes nested);
typedef struct {
    Expression *subject;
    SwitchArm *arms;
    Binding *outer;
    FlowState entry;
    int live, all_live;
} FlowArms;
FlowArms flow_begin_arms(Expression *subject, SwitchArm *arms);
void flow_enter_arm(FlowArms *scope, SwitchPattern *pattern);
void flow_leave_arm(FlowArms *scope, FlowRoutes routes);
FlowRoutes flow_finish_switch(FlowPlan plan);
void reset_bindings(void);
void bind_iteration(Statement *s);
void bind_catch(CatchClause *clause);
void bind_switch_pattern(SwitchPattern *pattern);
Type switch_arm_type(Expression *expression, SwitchArm *arm, int exact);
static inline unsigned char string_literal_byte(const char **input, const char *end) {
    const char *begin = *input;
    unsigned char byte = (unsigned char)*begin++;
    if (byte == '\\' && begin < end) {
        byte = (unsigned char)*begin++;
        switch (byte) {
        case 'n': byte = '\n'; break;
        case 'r': byte = '\r'; break;
        case 't': byte = '\t'; break;
        case '"': case '\\': case '$': case 96: break;
        default: fail("unsupported string escape");
        }
    }
    *input = begin;
    return byte;
}

uint32_t character_literal_value(const char *text);
int comparison(const char *operator);
Function *function_bucket(const char *name);
Function *find_function(Token name);
Function *find_function_with_arity(Token name, unsigned count);
Function *find_function_call(Expression *call);
unsigned parameter_count(Function *function);
unsigned call_arity(Expression *args);
Function *class_constructor(Class *owner, Expression *args);
Function *method_at_arity(Class *owner, const char *name, unsigned arity);
int class_initializer(Function *fn);
Class *construction_type(Expression *creation, Class *declared, int tag);
Function *find_method(Class *owner, const char *name);
int same_function_signature(Function *left, Function *right);
Function *resolve_method(Expression *e, Binding *receiver);
Function *resolve_bound_method(Expression *e, Binding **receiver);
Function *resolve_static_method(Expression *e, Class *owner);
Function *resolve_struct_method(Expression *e, StructType *structure);
Function *resolve_enum_static_method(Expression *e, StructType *enumeration);
Class *find_class(Token name);
void require_struct_field_access(StructType *structure, Binding *field);
Binding *resolve_field(Expression *e);
Binding *native_index_field(Expression *e, int write);
Class *require_class(Token name);
Class *reference_class(Token name, int list_type);
int matches_embedded_constructor(Expression *creation, Class *leaf, int tag);
typedef enum {
    REFERENCE_MATCH, REFERENCE_WRONG_VIEW, REFERENCE_WRONG_SHAPE
} ReferenceRelation;
ReferenceRelation weak_reference_relation(Binding *source, Class *expected, int tag);
int weak_source_compatible(Binding *source, Class *expected, int tag);
void reject_owner_argument(Token use, const char *name);
void check_generic_reference(Token use, RuntimeType runtime, Class *leaf, int tag, int iterable);
int value_type_candidate(Type type);
int is_subclass(Class *actual, Class *expected);
int reference_assignable(Class *actual, Class *expected);
int implements_interface(Class *actual, Class *interface_type);
void validate_generic_constraints(void);
CollectionShape iterable_shape(int tag, Class *source, unsigned count);
void require_concrete(Class *class_type);
Binding *object_binding(Expression *e);
Binding *checked_reference_source(Expression *e, Class *expected, int list_type);
typedef enum {
    COLLECTION_INDEX, COLLECTION_COUNT, COLLECTION_CAPACITY, COLLECTION_EMPTY, COLLECTION_CLEAR,
    COLLECTION_RESERVE, COLLECTION_SWAP, COLLECTION_ADD, COLLECTION_INSERT, COLLECTION_REPLACE, COLLECTION_REMOVE_AT,
    COLLECTION_REMOVE, COLLECTION_CONTAINS, COLLECTION_INDEX_OF, COLLECTION_LAST_INDEX_OF,
    COLLECTION_REMOVE_ALL, COLLECTION_PRUNE, COLLECTION_JOIN, COLLECTION_UNION,
    COLLECTION_INTERSECTION, COLLECTION_DIFFERENCE, RUNTIME_METHOD, RUNTIME_WAIT
} BuiltinOperation;
typedef struct {
    BuiltinOperation operation;
    Type result;
    int writes_buffer;
    ReadyOp *ready;
    unsigned arity;
    Type arguments[3];
} BuiltinMethod;

void require_runtime_arguments(Expression *call, Binding *receiver, BuiltinMethod *method);
void require_callback_constructor(Statement *statement);

ReferenceKind check_builtin_index(Expression *e, Binding *receiver, int write);
BuiltinMethod resolve_builtin_method(Expression *e, Binding *receiver);
Binding *indexed_stream_map(Expression *call);
Type hint(Expression *e);
Type primitive_method_result(Expression *call, Type source);
Type enum_integer_input(Expression *call);
Type require_enum_static_intrinsic(Expression *call, StructType *enumeration);
Binding *require_ready_buffer(Expression *first, const char *method, int writes);
Type enum_integer_result(Expression *call);
int callable_may_skip(Expression *call, Binding *binding);
const ResolvedDefaultCall *resolve_default_call(Expression *call, Type receiver);
struct MeoCursorQuery;
void compiler_cursor_defaults(struct MeoCursorQuery *, Type);
Function *compiler_default_binding(Type receiver, Token method);
int has_fractional_literal(Expression *e);
uint64_t checked_integer_literal(const char *text, Type type, int negative);
double checked_float_literal(const char *text, Type type);
void require_interpolatable_scalar(Type type);
Function *require_scalar_formatter(Type type, Function *target);
typedef enum { RESOURCE_NAMED, RESOURCE_FACTORY, RESOURCE_CLOSED } ResourceContractKind;

Function *resolve_resource_release(Token name, ResourceContractKind kind, Function *factory);
int same_resource_place(Expression *a, Expression *b);
void validate_external_call(Expression *call);
int validate_native_local(Binding *parameter, Binding *local, Token site);
Function *resolve_resource_factory(Statement *s, Function **opener_out);
Function *resolve_resource_field_factory(Expression *source, Binding *field);
void require_resource_transfer(const Binding *source, const char *diagnostic);
void bind_resource_contract(Binding *binding, Function *release);
void bind_parameter(Binding *parameter);
void resolve_parameter(Function *function, Binding *parameter);
void validate_return_ownership(Expression *value);
void validate_functions(int require_main);
void specialize_functions(void);
void discover_specializations(void);
void seal_specializations(void);
int generic_method_named(const char *name);
Function *generic_implementation(Function *root, Class *class_type);
Function *resolved_specialization(Expression *call, Function *method);
Function *specialize_call(Expression *call, TypeArgument *arguments);
Function *specialize_method_call(Expression *call, Function *method, TypeArgument *arguments);
GenericSignature *generic_signature(Token name);
GenericSignature *generic_method_signature(Function *method);
int same_pattern_name(Token left, Token right);
int match_pattern_arguments(TypeArgument *arguments, TypePattern *patterns, TypeArgument *slots);
int generic_method_signature_matches(Function *left, Function *right);
GenericConstraintRelation generic_method_constraints_relation(Function *required, Function *implementation);
Token inferred_type_use(Token name, TypeArgument *arguments);
typedef struct {
    Expression *input;
    Binding *parameter;
    unsigned index;
    /* Invocation-local semantic plan, rebuilt from the current binding scope.
       No C addresses or temporaries; never cache bindings across traversals. */
    Binding *native_source;
    Type native_element;
    int native_nullable;
} CallArgument;

void require_buffer_write(const Binding *buffer);
Binding *buffer_argument_binding(CallArgument *bound, unsigned order);
Binding *list_swap_argument(Expression *call, Binding *receiver);
int native_view_readonly(const Binding *backing);
Binding *resource_argument_binding(CallArgument *bound, unsigned order);

void require_positional_arguments(Expression *call);
int native_async_pointer(Binding *parameter);
typedef struct {
    Function *function;
    Expression *timeout, *errors;
    unsigned handles;
    int stream;
} BufferWorkerCall;
BufferWorkerCall resolve_buffer_worker(Expression *call, Binding *binding);
Function *resolve_resource_wait(Expression *call, Binding *binding, int indirect);
CallArgument *bind_native_arguments(Expression *argument, Function *function, unsigned count);
CallArgument *plan_native_arguments(Expression *argument, Function *function, unsigned count);
CallArgument *bind_call_arguments(Expression *argument, Function *function, unsigned count);
static inline int is_null_literal(Expression *e) {
    return e->kind == LITERAL && equal(e->token.text, "null");
}

void require_conditional_target(const Binding *binding);
void require_variable(const Binding *binding, const char *name);
Binding *assignment_local(Statement *s);
void require_mutable_path(Expression *dest);
void require_struct_place(Expression *place, int receiver);
Class *require_constructor_identity(Statement *statement);
void require_template_value(Expression *value, Type type);
Function *resolve_template_operation(Token site, const char *role);
void require_local_write(Binding *binding);
void require_field_write(Expression *dest, Binding *binding);
typedef enum {
    VALUE_MATCH, VALUE_NEEDS_PRESENCE, VALUE_WRONG_TYPE
} ValueRelation;

ValueRelation value_relation(Type expected, Type actual, int optional);
int integer_literal_fits(const char *text, Type type, int negative, uint64_t *magnitude);
int float_literal_fits(const char *text, Type type, double *number);
Type flow_read_type(Binding *local);
int channel_blocks(StructType *endpoint, const char *method);
void require_transferable_field(Binding *field);
Binding *require_resource_field(Expression *expression);
void require_release_match(Function *source, Function *destination);
void require_embedded_member(Expression *arg, Class *leaf, int tag, const char *role, const char *operation);
Binding *require_pointer_copy(Expression *e, Type receiver_type, PointerCopy operation, Expression **args);
void require_bounded_copy(Expression *e, const char *name);
void require_enum_intrinsic(Expression *e, StructType *structure);
void require_jump_scope(StatementKind kind, int target, int handlers, int cleanup, const Token *use);
void require_return_shape(Expression *value, Type type, Function *release);
void require_function_exit(Function *function, int falls_through);
void require_implicit_super(Function *function);
int function_borrow_eligible(Function *function);
int function_resource_eligible(Function *function);
void require_resource_callee(Function *function);
void require_resource_result(Function *function);
void require_resource_parameter(Function *function, int parsing);
int default_throw_wrapper(Function *function);
int forwards_string_views(Function *function);
void require_nonopaque_field(StructType *type);
int callable_shape_matches(StructType *callable, Function *function);
int native_requires_atomic_safe(Function *function);
void require_member_name_available(Function *method, Binding *fields, const char *kind);
void require_exception_field(Binding *field, int resolved);
void require_no_exception_field(StructType *type);
void require_nonopaque_array(StructType *type);
void require_super_position(Function *function, Statement *statement);
StructType *require_exception_type(Type type);
void require_static_constructor(Binding *field);
void require_class_field_storage(Type type, int tag, Token use);
void require_resource_result_use(Function *function, int transferred);
void require_owned_result_use(Function *function, int constructor);
void require_resource_replaceable(Binding *binding);
void require_variable_type(Type type, const char *name);
void require_nontransfer(Expression *input);
Expression *set_transfer_context(Expression *input);
void require_transfer_context(Expression *input);
void discover_transfer_value(Expression *input, Type expected, Class *referent);
void require_buffer_dispatch(Binding *parameter);
void require_nonexception_local(Type type);
void require_defined_value_type(StructType *type);
void require_catch_type(StructType *type, int complete);
void require_ready_range(Expression *call, int indexed);
void require_ready_timeout(Expression *timeout, const char *name);
void require_method_generics(Expression *call, Function *method);
void require_weak_collection_feature(Token use, int weak_key, int set);
int weak_collection_disabled(int set);
void require_generic_pointer_free(Type type);
void require_effect_region(const char *operation, int in_finally, int in_atomic, int in_static);
int builtin_yield(Expression *call);
Binding *require_await_target(Expression *value);
Function *require_task_initializer(Expression *expression, Class *owner);
void require_comparison(Type type, const char *op, int optional);
void require_arithmetic(Type type, const char *op, int optional);
void require_equal_layout(Type left, Type right);
int shift_operator(const char *op);
int bit_operator(const char *op);
BitLayout bit_layout(Type type, const char *op);
void check_shift_count(Expression *e, Type type);
typedef struct {
    Binding *binding;
    Expression *source;
    int resolve_child;
} AssignmentTarget;
AssignmentTarget checked_assignment_target(Statement *s);
Class *checked_child_source(AssignmentTarget target);
void check_weak_input(Expression *e, Class *owner);
Binding *checked_type_operand(Expression *e);
void require_exception_value(Expression *e, Token token);
void require_invocation(Expression *e);
void require_channel_limits(Expression *limits);
typedef struct { Function *start, *stop, *handler, *closure; } CallbackTargets;
CallbackTargets checked_callback_targets(Statement *s);
void require_local_initializer(Statement *s, Type type);
enum { EXPR_STRONG = 1u, EXPR_EMBEDDED = 2u, EXPR_ENVIRONMENT = 4u };
unsigned binding_ownership(const Binding *binding);
unsigned expression_ownership(Expression *e);
void require_callable_store(Expression *e);
void require_argument_ownership(Expression *e);
Binding *require_native_constructor(Statement *s);
void require_embedded_callable_create(Expression *e, Binding *field);
void require_native_array(Binding *parameter, Expression *input);
StructType *require_closure_context(Expression *e, Type expected);
void require_value_type(Type expected, Type actual, int optional);
void require_conversion_syntax(Expression *e);
void require_default_constructor(Expression *argument);
Binding *class_copy_source(Statement *s, Class *owner);
void require_constructible(StructType *structure);
void require_field_argument(StructType *structure, Binding *field, Expression *arg);
void require_callable_local(Binding *local);
Function *require_function_target(Expression *e, Function *target);
void require_callable_slot(StructType *callable, CallableParameter *parameter, Expression *argument);
int embedded_set_destination(int tag, Expression *destination);
int set_algebra(BuiltinOperation op);
void require_collection_arguments(Expression *e, int tag, BuiltinOperation op);
void require_reassignable(Binding *binding);
void require_value_binding(Binding *binding);
Type expression_value_type(Expression *e);
Function *resolve_callable_reference(Expression *expression, StructType *callable, Binding **receiver);
void analyze_closure(Function *lambda, StructType *callable);
StructType *analyze_task_closure(Function *body, Type result);
int snapshot_cursor(Class *cursor);
int task_result_supported(StructType *structure, int isolate);
void require_task_result(Type result, int isolate);
void require_channel_operation(Expression *call, Binding *local, StructType *endpoint);
int isolate_value(Type type);
GenericSignature *callable_pattern(TypePattern *pattern);
void validate_specialization_types(void);
FILE *open_function_output(void);
int generic_function_export(Token name);
int generic_class_export(Token name);
int generic_interface_export(Token name);
int generic_alias_export(Token name);
void validate_generic_alias_names(void);
void validate_deferred_class_fields(void);
StructType *intern_generic_alias(GenericTypeUse *use);
StructType *resolve_generic_alias(GenericTypeUse *use);
void validate_pending_layouts(void);
Class *resolve_generic_class(GenericTypeUse *use);
void validate_late_generic_classes(void);
void resolve_final_read(Expression *e);
void validate_module_finals(void);
void validate_selective_imports(SourceUnit *units);

struct MeoSourceBuild;
typedef struct NativeUse {
    Function *caller;
    const char *symbol;
    struct NativeUse *next;
} NativeUse;
int compiler_uses_helper(void *context, const char *name);
const char *compiler_select_sources(struct MeoSourceBuild *build);
void emit_program(struct MeoSourceBuild *build);

typedef enum {
    MEO_SEMANTIC_LOCAL_DECLARATION = 1,
    MEO_SEMANTIC_PARAMETER_DECLARATION,
    MEO_SEMANTIC_LOCAL_REFERENCE,
    MEO_SEMANTIC_FIELD_REFERENCE,
    MEO_SEMANTIC_FUNCTION_REFERENCE,
    MEO_SEMANTIC_CLASS_REFERENCE,
    MEO_SEMANTIC_STRUCT_REFERENCE,
    MEO_SEMANTIC_ENUM_MEMBER_REFERENCE,
    MEO_SEMANTIC_ALIAS_DECLARATION,
    MEO_SEMANTIC_ALIAS_REFERENCE,
    MEO_SEMANTIC_LABEL_DECLARATION,
    MEO_SEMANTIC_LABEL_REFERENCE
} MeoSemanticEventKind;
typedef struct SemanticObserver {
    void (*cursor)(void *, Expression *);
    void *context;
    int (*event)(void *context, int kind, const Token *token, Type type,
                 const void *target, const void *owner);
} SemanticObserver;

#include "context/compiler_context.h"

static inline void semantic_cursor(Expression *expression) {
    SemanticObserver *observer = meo_context->semantic_observer;
    if (observer && observer->cursor && (expression->kind == CALL || expression->kind == METHOD))
        observer->cursor(observer->context, expression);
}

static inline void semantic_observe(int kind, const Token *token, Type type,
                                    const void *target, const void *owner) {
    if (meo_context && meo_context->semantic_observer &&
        meo_context->semantic_observer->event)
        meo_context->semantic_observer->event(
            meo_context->semantic_observer->context, kind, token, type,
            target, owner);
}

#endif
