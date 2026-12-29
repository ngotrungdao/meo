#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_names.h"

#include "../core/suspension_graph.h"

static Target unknown;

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
    if (expression->base_call) return 1;
    /* A base-typed owner can dispatch to a suspending override. */
    return receiver->type == OBJECT && !receiver->static_member &&
           receiver->local_owner && receiver->local_owner->resource_class == receiver->class_type &&
           expression->left->kind == VARIABLE && !equal(expression->left->token.text, "this");
}
