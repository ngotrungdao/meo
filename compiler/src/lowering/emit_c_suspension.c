#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_names.h"

/* Lowering resolves overloads, named arguments and dispatch. Keep that information
   on the source statements so multiple copies of a finally body share one flow. */
typedef struct SuspensionCall Call;
typedef struct SuspensionNode Node;
typedef struct Instance Instance;
typedef struct Target Target;
typedef struct Variable Variable;

struct SuspensionCall {
    Function *direct;
    CallArgument *bound;
    Expression *indirect;
    const char *name;
    int cleanup, launch, exact;
    const char *atomic;
    Call *next;
};

/* Immutable sets. NULL is the empty set (including a result still pending).
   Unknown is distinct: reading mutable storage cannot prove a safe target. */
struct Target {
    Function *function;
    Variable *captures;
    Target *next;
};
static Target unknown;

struct Variable {
    const char *name;
    Target *values;
    Variable *next;
};

typedef struct User {
    Instance *caller;
    struct User *next;
} User;

struct Instance {
    Function *function;
    Variable *inputs;
    Target *returns;
    const char *operation;
    const char *atomic_restriction;
    User *users;
    int queued;
    Instance *next, *pending;
};

struct SuspensionNode {
    Function *function;
    const char *operation;
    const char *atomic_restriction;
    Target *dispatch, *closures, *direct;
    Call *initializers;
    int has_restricted_calls, registered;
    Instance *instances;
    Node *next;
};

static Node *node_for(Function *function) {
    if (!function->suspension) {
        function->suspension = allocate(sizeof(Node));
        function->suspension->function = function;
    }
    return function->suspension;
}

static Node *current_node(EmitCContext *ctx) {
    Node *node = node_for(ctx->current_function);
    if (!node->registered) {
        node->registered = 1;
        node->next = ctx->effect_functions;
        ctx->effect_functions = node;
    }
    return node;
}

static const char *atomic_region(EmitCContext *ctx) {
    return ctx->static_initializer ? "static initialization" : "atomic blocks";
}

void emit_c_note_scoped_borrow(EmitCContext *ctx) {
    Node *n = current_node(ctx);
    n->has_restricted_calls = ctx->check_restricted_calls = 1;
}

void emit_c_note_suspension(EmitCContext *ctx, const char *operation) {
    if (ctx->finally_depth)
        fail("%s is not allowed in finally", operation);
    if (ctx->atomic_depth)
        fail("%s is not allowed in %s", operation, atomic_region(ctx));
    if (ctx->current_function)
        current_node(ctx)->operation = operation;
}

/* Unlike suspension, these effects are permitted in ordinary finalizers. */
static void emit_c_note_atomic_restriction(EmitCContext *ctx, const char *operation) {
    if (ctx->atomic_depth)
        fail("%s is not allowed in %s", operation, atomic_region(ctx));
    if (ctx->current_function)
        current_node(ctx)->atomic_restriction = operation;
}

void emit_c_note_native(EmitCContext *ctx, Function *function) {
    emit_c_reference(ctx, function);
    if (function && !function->atomic_safe)
        emit_c_note_atomic_restriction(ctx, emit_c_format("native call '%s' without atomic_safe", function->name.text));
}

static Call *record_call(EmitCContext *ctx, const char *name) {
    Node *node = current_node(ctx);
    Statement *site = ctx->current_statement;
    Call **head = site ? &site->effect_calls : &node->initializers;
    Call *call = allocate(sizeof(*call));
    call->name = name;
    if (ctx->finally_depth)
        call->cleanup = node->has_restricted_calls = ctx->check_restricted_calls = 1;
    if (ctx->atomic_depth) {
        call->atomic = atomic_region(ctx);
        node->has_restricted_calls = ctx->check_restricted_calls = 1;
    }
    call->next = *head;
    return *head = call;
}

void emit_c_note_call(EmitCContext *ctx, Function *function, CallArgument *arguments, Expression *result) {
    if (function->external) {
        emit_c_note_native(ctx, function);
        return;
    }
    emit_c_reference(ctx, function);
    if (!ctx->current_function) return;
    Call *call = record_call(ctx, function->name.text);
    call->direct = function;
    call->bound = arguments;
    if (result) {
        result->call_result = call;
        call->exact = result->exact_receiver;
        if (!function->virtual_root || call->exact)
            result->direct_call = function;
    }
}

void emit_c_note_callable_call(EmitCContext *ctx, StructType *signature, Expression *expression) {
    if (!ctx->current_function) return;
    Call *call = record_call(ctx, signature->name.text);
    call->indirect = expression;
    expression->call_result = call;
}

void emit_c_note_task(EmitCContext *ctx, Function *body) {
    emit_c_reference(ctx, body);
    if (!ctx->current_function) return;
    if (body->isolate_body)
        emit_c_note_atomic_restriction(ctx, "isolate creation");
    Call *call = record_call(ctx, body->name.text);
    call->direct = body;
    call->launch = 1;
}

static int contains(Target *set, Function *function, Variable *captures) {
    for (; set; set = set->next)
        if (set->function == function && set->captures == captures) return 1;
    return 0;
}

static Target *add(Target *set, Function *function, Variable *captures) {
    if (set == &unknown || contains(set, function, captures)) return set;
    Target *target = allocate(sizeof(*target));
    *target = (Target){function, captures, set};
    return target;
}

void emit_c_note_dispatch_target(Function *root, Function *target) {
    Node *node = node_for(root);
    node->dispatch = add(node->dispatch, target, NULL);
}

int emit_c_exact_receiver(Expression *expression, Binding *receiver) {
    /* A local owner must be initialized with exactly its declared class.
       Constructor 'this' may instead belong to a derived instance. */
    return receiver->type == OBJECT && !receiver->static_member &&
           expression->left->kind == VARIABLE && !equal(expression->left->token.text, "this");
}

static Target *resolved(Function *fn, int exact) {
    if (!fn->virtual_root || exact) {
        Node *node = node_for(fn);
        if (!node->direct) node->direct = add(NULL, fn, NULL);
        return node->direct;
    }
    Target *targets = node_for(fn->virtual_root)->dispatch;
    return targets ? targets : &unknown;
}

/* The ownership pass uses the same dispatch set and argument permutation
   as suspension. A missing target never supplies a read-only proof. */
int emit_c_resource_targets(Expression *e, Expression *arg, Function *indirect,
                            ResourceTarget visit, void *context) {
    Call *call = e->call_result;
    if (!call) return 0;
    Function *fn = call->direct ? call->direct : indirect;
    if (!fn || call->launch) return 0;
    unsigned index = 0;
    if (arg) {
        Expression *input = e->arguments;
        while (input && input != arg) { input = input->next; ++index; }
        if (!input) return 0;
        if (call->bound) index = call->bound[index].index;
    }
    Target *targets = resolved(fn, call->direct && call->exact);
    if (!targets || targets == &unknown) return 0;
    for (Target *t = targets; t; t = t->next) {
        Binding *p = t->function->parameters;
        for (unsigned i = 0; arg && p && i < index; ++i) p = p->next;
        if (arg && (!p || p->type != WEAK)) return 0;
        if (!visit(context, t->function, arg ? p->name : "this")) return 0;
    }
    return 1;
}
