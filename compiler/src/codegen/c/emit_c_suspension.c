#include "emit_c_lowering.h"
#include "emit_c_names.h"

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

static Target *join(Target *set, Target *other) {
    if (other == &unknown) return other;
    for (; other; other = other->next)
        set = add(set, other->function, other->captures);
    return set;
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

static int callable(Type type) {
    StructType *s = struct_for_type(base_value_type(type));
    return s && s->callable_type;
}

static Variable *variable(Variable *env, const char *name, Target *values) {
    Variable *v = allocate(sizeof(*v));
    *v = (Variable){name, values, env};
    return v;
}

static Variable *lookup(Variable *env, const char *name) {
    for (; env; env = env->next)
        if (equal(name, env->name)) return env;
    return NULL;
}

static Target *read_local(Variable *env, const char *name) {
    Variable *v = lookup(env, name);
    return v ? v->values : &unknown;
}

static Variable *copy_env(Variable *env) {
    Variable *copy = NULL;
    for (; env; env = env->next)
        copy = variable(copy, env->name, env->values);
    return copy;
}

static int merge(Variable *dest, Variable *src) {
    int changed = 0;
    for (; dest; dest = dest->next) {
        Target *before = dest->values;
        dest->values = join(before, read_local(src, dest->name));
        changed |= before != dest->values;
    }
    return changed;
}

static int same_inputs(Variable *a, Variable *b) {
    for (; a && b; a = a->next, b = b->next) {
        if (!equal(a->name, b->name)) return 0;
        if (a->values == b->values) continue;
        if (a->values == &unknown || b->values == &unknown) return 0;
        for (Target *t = a->values; t; t = t->next)
            if (!contains(b->values, t->function, t->captures)) return 0;
        for (Target *t = b->values; t; t = t->next)
            if (!contains(a->values, t->function, t->captures)) return 0;
    }
    return !a && !b;
}

/* Recursive higher-order code can build arbitrarily nested closures. Widen
   excess shapes to unknown rather than dropping a possible suspension. */
enum { MAX_SHAPES = 128 };

static Variable *capture(Function *function, Variable *env) {
    Variable *copy = NULL;
    for (Binding *b = function->captures; b; b = b->next)
        if (callable(b->type))
            copy = variable(copy, b->name, read_local(env, b->name));
    return copy;
}

static Target *closure(Function *function, Variable *env) {
    Node *node = node_for(function);
    Variable *values = capture(function, env);
    unsigned count = 0;
    for (Target *t = node->closures; t; t = t->next) {
        if (same_inputs(t->captures, values)) return add(NULL, function, t->captures);
        ++count;
    }
    if (count >= MAX_SHAPES) return &unknown;
    node->closures = add(node->closures, function, values);
    return add(NULL, function, values);
}

typedef struct {
    Instance *pending, *current;
    Statement *site;
} Analysis;

static void enqueue(Analysis *a, Instance *i) {
    if (i->queued) return;
    i->queued = 1;
    i->pending = a->pending;
    a->pending = i;
}

static Instance *instance(Analysis *a, Function *fn, Variable *inputs) {
    Node *node = node_for(fn);
    unsigned count = 0;
    for (Instance *i = node->instances; i; i = i->next) {
        if (same_inputs(i->inputs, inputs)) return i;
        ++count;
    }
    if (count >= MAX_SHAPES) {
        for (Variable *v = inputs; v; v = v->next) v->values = &unknown;
        for (Instance *i = node->instances; i; i = i->next)
            if (same_inputs(i->inputs, inputs)) return i;
    }
    Instance *i = allocate(sizeof(*i));
    i->function = fn;
    i->inputs = inputs;
    i->operation = node->operation;
    i->atomic_restriction = node->atomic_restriction;
    i->next = node->instances;
    node->instances = i;
    enqueue(a, i);
    return i;
}

static void depend(Instance *callee, Instance *caller) {
    for (User *u = callee->users; u; u = u->next)
        if (u->caller == caller) return;
    User *u = allocate(sizeof(*u));
    *u = (User){caller, callee->users};
    callee->users = u;
}

static Target *invoke(Analysis *a, Variable *env, Call *call);

/* Local names are unique per function and cannot contain a dot. Only
   direct fields of proven unaliased owners get entries in the environment. */
static const char *place(Expression *e) {
    if (e->kind == VARIABLE) return e->token.text;
    if (e->kind == FIELD && e->left->kind == VARIABLE)
        return emit_c_format("%s.%s", e->left->token.text, e->token.text);
    return NULL;
}

static Target *value(Analysis *a, Variable *env, Expression *e) {
    if (!e) return NULL;
    if (e->callable_target) return resolved(e->callable_target, e->exact_receiver);
    if (e->call_result) return invoke(a, env, e->call_result);
    const char *name = place(e);
    if (name) return read_local(env, name);
    if (e->kind == LAMBDA) return closure(e->lambda, env);
    if (e->kind == SWITCH_EXPRESSION) {
        Target *result = NULL;
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
            result = join(result, value(a, env, arm->result));
        return result;
    }
    if (e->coalesce_throw_line) return value(a, env, e->left);
    if (e->kind == BINARY && equal(e->token.text, "??"))
        return join(value(a, env, e->left), value(a, env, e->right));
    if (e->kind == LITERAL && equal(e->token.text, "null")) return NULL;
    return &unknown;
}

static void suspend(Analysis *a, Call *call, const char *operation) {
    if (call->cleanup || call->atomic) {
        locate(a->site->token);
        fail("call to '%s' may suspend via '%s' and is not allowed in %s",
             call->name, operation, call->cleanup ? "finally" : call->atomic);
    }
    if (!a->current->operation) a->current->operation = operation;
}

/* A read-only helper may copy callback fields and invoke local callbacks.
   No receiver calls, weak alias creation, forwarding or captured owners. */
static int callback_read(Function *fn, Expression *e) {
    if (e->kind == VARIABLE) return 1;
    if (e->kind == FIELD && e->left->kind == VARIABLE && e->weak_access) {
        /* A bound method could mutate its receiver when invoked. */
        for (Binding *p = fn->parameters; p; p = p->next)
            if (p->type == WEAK && p->class_type && equal(p->name, e->left->token.text))
                for (Binding *f = p->class_type->fields; f; f = f->next)
                    if (equal(f->name, e->token.text)) return callable(f->type) && !f->static_member;
        return 0;
    }
    return e->kind == BINARY && equal(e->token.text, "??") &&
           callback_read(fn, e->left) && callback_read(fn, e->right);
}

static int reads_only(Function *fn, Statement *s) {
    for (; s; s = s->next) {
        switch (s->kind) {
        case DECLARE:
            if (!callable(s->type) || !s->value || !callback_read(fn, s->value)) return 0;
            break;
        case INVOKE:
            if (s->value->kind != CALL || s->value->arguments ||
                !s->value->left || s->value->left->kind != VARIABLE) return 0;
            break;
        case BLOCK: case TRY:
            if (s->catches || !reads_only(fn, s->body) || !reads_only(fn, s->finally_body)) return 0;
            break;
        default: return 0;
        }
    }
    return 1;
}

int emit_c_reads_only(Function *fn) {
    return !fn->external && !fn->owner && !fn->struct_owner && !fn->virtual_root &&
           !fn->task_body && !fn->captures && reads_only(fn, fn->body);
}

/* Rebind field facts at constructor and weak parameter boundaries.
   An absent source never proves an empty target set. */
static Variable *callback_fields(Variable *inputs, Class *type, const char *name,
                                 Variable *env, const char *source) {
    if (!type) return inputs;
    for (Binding *f = type->fields; f; f = f->next) {
        if (!callable(f->type) || f->static_member || f->initializer) continue;
        Target *targets = source ? read_local(env, emit_c_format("%s.%s", source, f->name)) : &unknown;
        inputs = variable(inputs, emit_c_format("%s.%s", name, f->name), targets);
    }
    return inputs;
}

static int weak_reader(Function *fn, Binding *p) {
    return p->type == WEAK && !p->list_type && p->class_type && emit_c_reads_only(fn);
}

static Variable *call_inputs(Analysis *a, Variable *env, Call *call, Function *fn, Variable *captures) {
    Variable *inputs = copy_env(captures);
    Expression *arg = call->indirect ? call->indirect->arguments : NULL;
    unsigned count = call->bound ? parameter_count(fn) : 0;
    unsigned index = 0;
    for (Binding *p = fn->parameters; p; p = p->next, ++index) {
        if (callable(p->type) || weak_reader(fn, p)) {
            Expression *source = arg;
            for (unsigned k = 0; k < count; ++k)
                if (call->bound[k].index == index) { source = call->bound[k].input; break; }
            if (p->type == WEAK)
                inputs = callback_fields(inputs, p->class_type, p->name, env,
                                         source && source->kind == VARIABLE ? source->token.text : NULL);
            else
                inputs = variable(inputs, p->name, source ? value(a, env, source) : &unknown);
        }
        if (arg) arg = arg->next;
    }
    return inputs;
}

static Target *apply(Analysis *a, Variable *env, Call *call, Function *fn, Variable *captures) {
    Instance *callee = instance(a, fn, call_inputs(a, env, call, fn, captures));
    if (call->launch) return NULL;
    depend(callee, a->current);
    if (callee->operation) suspend(a, call, callee->operation);
    if (callee->atomic_restriction) {
        if (call->atomic) {
            locate(a->site->token);
            fail("call to '%s' reaches %s and is not allowed in %s",
                 call->name, callee->atomic_restriction, call->atomic);
        }
        if (!a->current->atomic_restriction)
            a->current->atomic_restriction = callee->atomic_restriction;
    }
    return callee->returns;
}

static Target *invoke(Analysis *a, Variable *env, Call *call) {
    if (call->launch)
        return apply(a, env, call, call->direct, capture(call->direct, env));
    Target *targets = call->direct ? resolved(call->direct, call->exact) :
                                     value(a, env, call->indirect->left);
    if (targets == &unknown) {
        suspend(a, call, "unknown callable");
        return &unknown;
    }
    Target *result = NULL;
    for (Target *t = targets; t; t = t->next)
        result = join(result, apply(a, env, call, t->function, t->captures));
    return result;
}

/* Each arm starts with its own bindings. Branch exits project back onto
   the names visible at entry. Unreachable and empty scopes are distinct. */
typedef struct Exit {
    Variable *values;
    int reached;
} Exit;

typedef struct Control {
    Statement *statement;
    Exit breaks, continues;
    Variable *exceptions;
    struct Control *outer;
} Control;

static void arrive(Exit *out, Variable *env) {
    if (out->reached) merge(out->values, env);
    else *out = (Exit){copy_env(env), 1};
}

static void replace(Variable *dest, Variable *src) {
    for (; dest; dest = dest->next)
        dest->values = read_local(src, dest->name);
}

static void calls(Analysis *a, Variable *env, Statement *site, Call *head) {
    a->site = site;
    for (Call *c = head; c; c = c->next) invoke(a, env, c);
}

static int block(Analysis *a, Statement *s, Variable *env, Control *control);

static void branch(Analysis *a, Statement *body, Variable *entry, Control *control, Exit *out) {
    Variable *path = copy_env(entry);
    if (block(a, body, path, control)) arrive(out, path);
}

static void loop(Analysis *a, Statement *s, Variable *env, Control *control) {
    Control frame = {.statement = s, .outer = control};
    /* A built-in loop evaluates its source once. Custom cursors have
       already expanded to a scoped constructor and an ordinary while. */
    if (s->kind == FOR_IN) calls(a, env, s, s->effect_calls);
    int changed;
    do {
        if (s->kind == WHILE) calls(a, env, s, s->effect_calls);
        branch(a, s->body, env, &frame, &frame.continues);
        changed = frame.continues.reached && merge(env, frame.continues.values);
    } while (changed);
    /* The loop may execute zero times. A break does not feed the header. */
    if (frame.breaks.reached) merge(env, frame.breaks.values);
}

static int try_block(Analysis *a, Statement *s, Variable *env, Control *control) {
    /* An exception or cancellation may leave before or after any assignment.
       Keep those states separate from the successful fallthrough path. */
    Control frame = {.statement = s, .outer = control, .exceptions = copy_env(env)};
    Exit normal = {0};
    branch(a, s->body, env, &frame, &normal);
    Variable *caught = copy_env(frame.exceptions);
    for (CatchClause *c = s->catches; c; c = c->next)
        branch(a, c->body, caught, &frame, &normal);
    if (s->finally_body) {
        block(a, s->finally_body, frame.exceptions, control);
        if (normal.reached && !block(a, s->finally_body, normal.values, control)) return 0;
    }
    if (normal.reached) replace(env, normal.values);
    return normal.reached;
}

static void jump(Analysis *a, StatementKind kind, Variable *env, Control *control) {
    /* Break/continue can cross finalizers that replace a callable. */
    for (Control *f = control; f; f = f->outer) {
        Statement *s = f->statement;
        if (s->kind == TRY) {
            if (!block(a, s->finally_body, env, f->outer)) return;
        } else if (kind == BREAK || s->kind != SWITCH) {
            arrive(kind == BREAK ? &f->breaks : &f->continues, env);
            return;
        }
    }
}

/* Replay only constructor paths that cannot publish this or mutate fields
   indirectly. The ordinary branch merge retains every possible target. */
static int constructor_stores(Statement *s) {
    for (; s; s = s->next) {
        if (s->kind == IF) {
            if ((s->value->kind != VARIABLE && s->value->kind != LITERAL) ||
                !constructor_stores(s->body) || !constructor_stores(s->alternative)) return 0;
        } else if (s->kind != ASSIGN || s->assign_if_absent || s->destination->kind != FIELD ||
                   s->destination->left->kind != VARIABLE ||
                   !equal(s->destination->left->token.text, "this") ||
                   s->value->kind != VARIABLE || equal(s->value->token.text, "this")) return 0;
    }
    return 1;
}

static Variable *owner_fields(Analysis *a, Variable *env, Statement *owner) {
    Class *type = owner->resource_class;
    if (!type || type->base || owner->callback_exposed) return env;
    Function *ctor = type->constructor;
    if (!ctor) return callback_fields(env, type, owner->token.text, NULL, NULL);
    Call *call = owner->effect_calls;
    if (!call || call->direct != ctor || !constructor_stores(ctor->body)) return env;
    Variable *fields = callback_fields(NULL, type, "this", NULL, NULL);
    if (!fields) return env;
    Variable *inputs = call_inputs(a, env, call, ctor, fields);
    block(a, ctor->body, inputs, NULL);
    a->site = owner;
    return callback_fields(env, type, owner->token.text, inputs, "this");
}

static int block(Analysis *a, Statement *s, Variable *env, Control *control) {
    for (; s; s = s->next) {
        if (s->kind == WHILE || s->kind == FOR_IN) {
            loop(a, s, env, control);
            continue;
        }
        calls(a, env, s, s->effect_calls);
        switch (s->kind) {
        case DECLARE: case OWN: case OBSERVE:
            if (callable(s->type))
                env = variable(env, s->token.text, value(a, env, s->value));
            env = owner_fields(a, env, s);
            break;
        case ASSIGN: {
            const char *name = place(s->destination);
            Variable *v = name ? lookup(env, name) : NULL;
            if (!v) break;
            v->values = value(a, env, s->value);
            for (Control *f = control; f; f = f->outer) {
                Variable *saved = lookup(f->exceptions, v->name);
                if (saved) saved->values = join(saved->values, v->values);
            }
            break;
        }
        case IF: {
            Exit out = {0};
            branch(a, s->body, env, control, &out);
            branch(a, s->alternative, env, control, &out);
            if (!out.reached) return 0;
            replace(env, out.values);
            break;
        }
        case SWITCH: {
            Control frame = {.statement = s, .outer = control};
            int has_default = 0;
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next) {
                if (arm->pattern->kind == SWITCH_DEFAULT) has_default = 1;
                branch(a, arm->body, env, &frame, &frame.breaks);
            }
            if (!has_default) arrive(&frame.breaks, env);
            if (!frame.breaks.reached) return 0;
            replace(env, frame.breaks.values);
            break;
        }
        case BLOCK:
            if (!block(a, s->body, env, control)) return 0;
            break;
        case TRY:
            if (!try_block(a, s, env, control)) return 0;
            break;
        case CONTINUE: case BREAK:
            jump(a, s->kind, env, control);
            return 0;
        case RETURN:
            if (callable(a->current->function->type))
                a->current->returns = join(a->current->returns, value(a, env, s->value));
            return 0;
        case THROW: case RETHROW:
            return 0;
        default:
            break;
        }
    }
    return 1;
}

/* Iterate dependencies instead of descending the program's call stack.
   A result or effect that grows wakes every caller, including recursive ones. */
static void solve(Analysis *a) {
    while (a->pending) {
        Instance *i = a->current = a->pending;
        a->pending = i->pending;
        i->queued = 0;
        Target *returns = i->returns;
        const char *operation = i->operation;
        const char *restriction = i->atomic_restriction;
        Variable *env = copy_env(i->inputs);
        calls(a, env, NULL, i->function->suspension->initializers);
        block(a, i->function->body, env, NULL);
        if (returns != i->returns || operation != i->operation || restriction != i->atomic_restriction)
            for (User *u = i->users; u; u = u->next)
                enqueue(a, u->caller);
    }
}

static Variable *unknown_inputs(Function *fn) {
    Variable *inputs = capture(fn, NULL);
    for (Binding *p = fn->parameters; p; p = p->next)
        if (callable(p->type)) inputs = variable(inputs, p->name, &unknown);
        else if (weak_reader(fn, p))
            inputs = callback_fields(inputs, p->class_type, p->name, NULL, NULL);
    return inputs;
}

void emit_c_check_suspension(EmitCContext *ctx) {
    if (!ctx->check_restricted_calls) return;
    Analysis a = {0};
    for (Node *n = ctx->effect_functions; n; n = n->next)
        if (!unknown_inputs(n->function)) instance(&a, n->function, NULL);
    solve(&a);
    /* Also validate restricted calls in unreferenced functions. No call site supplies
       a proof about their callable parameters or captures. */
    for (Node *n = ctx->effect_functions; n; n = n->next)
        if (n->has_restricted_calls && !n->instances)
            instance(&a, n->function, unknown_inputs(n->function));
    solve(&a);
    for (Node *n = ctx->effect_functions; n; n = n->next)
        if (n->function->scoped_borrow)
            for (Instance *i = n->instances; i; i = i->next)
                if (i->operation) {
                    locate(n->function->name);
                    fail("%s borrow in '%s' may suspend via '%s'", n->function->scoped_borrow,
                         n->function->name.text, i->operation);
                }
}
