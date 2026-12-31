#ifndef MEO_COMPILER_CONTEXT_H
#define MEO_COMPILER_CONTEXT_H

/* Included after the internal compiler types. All pointers below are borrowed
   from this invocation or owned by its arena, never by the thread. */
typedef struct {
    Function *first, *last;
} FunctionBucket;

typedef enum { VALUE_INSTANCE, CLASS_INSTANCE, FUNCTION_INSTANCE, INSTANCE_KINDS } InstanceKind;

/* Value snapshots. No source, arena or callback address escapes the build. */
enum { DIAGNOSTIC_LIMIT = 16 };
typedef enum { DIAG_ERROR, DIAG_FATAL } DiagnosticSeverity;
typedef struct {
    size_t source_id, begin, end;
    char path[256];
} DiagnosticSpan;
typedef struct {
    uint32_t id;
    DiagnosticSeverity severity;
    DiagnosticSpan primary, declaration, origin;
    int legacy_line, truncated;
    char message[512];
} Diagnostic;
typedef struct {
    size_t count;
    int limit_reached;
    Diagnostic entries[DIAGNOSTIC_LIMIT];
} DiagnosticReport;

typedef struct CompilerContext {
    struct CompilerResources *resources;
    const char *source_path;
    int line;
    unsigned disabled_features;
    int library_namespace_planned;
    int allow_non_entry_main;
    SourceFile *sources;
    SourceRange location;
    DiagnosticReport *report;
    void (*debug_cleanup)(void *);
    void *debug_cleanup_data;
    SemanticObserver *semantic_observer;
    Function *semantic_function;
    Expression *resource_result_use;
    Expression *transfer_expression;
    struct CursorProof *cursor_proofs;

    Module *entry_module, *modules;
    SourceUnit *units;
    const void *(*package_resolver)(void *, const void *, const char *);
    void *package_context;
    int use_installed_providers;
    int (*default_binding_loader)(void *, const char *, const char *, struct MeoSource *, const void **);
    const char *(*readiness)(void *, const void *, const char *);
    struct DefaultBindingCache *default_bindings;
    struct SinkUnit *sink_units;
    unsigned module_scope_count;
    struct ReadyType *ready_types;
    ReadyOp *ready_ops;
    struct StandardIdentity *identities;

    int has_module_finals;
    Function *functions, **unindexed;
    Function *reply_handlers;
    FunctionBucket function_index[256];
    Class *classes, *current_class;
    StructType *structs, *struct_layouts, *current_struct;
    MapType *map_types;
    struct NestedList *nested_lists;
    Binding *locals, *declared;
    FlowState current_flow;
    int current_this_live;
    struct EffectState *effect_state;
    int effect_discovery;
    FILE *program_output;
    const char *program_entry_path;
    void *program_variables;
    unsigned program_step;
    unsigned next_iteration_id, lambda_count;

    struct GenericClass *generic_classes;
    struct GenericAlias *generic_aliases;
    struct GenericFunction *generics;
    Specialization *alias_specializations, *active;
    unsigned counts[INSTANCE_KINDS];
    int specializations_sealed;
    GenericTypeUse *type_uses, **type_use_tail, **next_type_use;
    struct PendingCall *generic_calls, **generic_call_tail, **next_generic_call;
    struct PendingIteration *pending_iterations;
    struct PendingConstraint *pending_constraints;
    struct BoundDeclaration *bound_declarations;
} CompilerContext;

/* A scoped accessor for existing internal passes. Only the invocation owns
   storage. Restoring the prior binding also handles nested host callbacks. */
extern _Thread_local CompilerContext *meo_context;
int compiler_check_sources(const struct MeoSource *, size_t, DiagnosticReport *);
void syntax_error(Token token, const char *format, ...);
void declaration_error(Token token, Token previous, const char *format, ...);
void compiler_stop(void);
Statement *try_statement(Parser *, int, Statement *(*)(Parser *, int));
int compiler_with_context(int (*action)(void *), void *input);

#endif
