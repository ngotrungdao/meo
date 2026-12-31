#include "../sema/sema_internal.h"
#include <stdarg.h>
#include <string.h>

#include "../core/suspension_graph.h"

static Target unknown;

static Node *node_for(Function *function) {
    if (!function->suspension) {
        function->suspension = allocate(sizeof(Node));
        function->suspension->function = function;
    }
    return function->suspension;
}

typedef struct EffectScopeSave {
    Function *function;
    Statement *statement;
    int finally_depth, atomic_depth, static_initializer;
    struct EffectScopeSave *previous;
} EffectScopeSave;

typedef struct EffectVisited {
    Function *function;
    struct EffectVisited *next;
} EffectVisited;

struct EffectState {
    Function *function;
    Statement *statement;
    int finally_depth, atomic_depth, static_initializer;
    int restricted;
    EffectScopeSave *saves;
    Node *nodes;
    EffectVisited *visited;
};

#define effects (*meo_context->effect_state)

static const char *effect_format(const char *pattern, ...) {
    va_list arguments;
    char local[256];
    int length;
    char *buffer;
    va_start(arguments, pattern);
    length = vsnprintf(local, sizeof(local), pattern, arguments);
    va_end(arguments);
    if (length < 0) fail("could not format effect diagnostic");
    buffer = allocate((size_t)length + 1);
    if ((size_t)length < sizeof(local)) {
        memcpy(buffer, local, (size_t)length + 1);
        return buffer;
    }
    va_start(arguments, pattern);
    vsnprintf(buffer, (size_t)length + 1, pattern, arguments);
    va_end(arguments);
    return buffer;
}

void sema_effects_reset(void) {
    meo_context->effect_state = allocate(sizeof effects);
}

static Node *current_node(void) {
    Node *node = node_for(effects.function);
    if (!node->registered) {
        node->registered = 1;
        node->next = effects.nodes;
        effects.nodes = node;
    }
    return node;
}

static void visit_effect_function(Function *function) {
    for (EffectVisited *entry = effects.visited; entry; entry = entry->next)
        if (entry->function == function) return;
    EffectVisited *entry = allocate(sizeof(*entry));
    *entry = (EffectVisited){function, effects.visited};
    effects.visited = entry;
}

static const char *atomic_region(void) {
    return effects.static_initializer ? "static initialization" : "atomic blocks";
}

static void push_scope(Function *function, Statement *statement,
                       int atomic_depth, int static_initializer) {
    EffectScopeSave *save = allocate(sizeof(*save));
    *save = (EffectScopeSave){effects.function, effects.statement, effects.finally_depth,
                             effects.atomic_depth, effects.static_initializer, effects.saves};
    effects.saves = save;
    effects.function = function;
    effects.statement = statement;
    effects.finally_depth = 0;
    effects.atomic_depth = atomic_depth;
    effects.static_initializer = static_initializer;
}

static void pop_scope(void) {
    EffectScopeSave *save = effects.saves;
    if (!save) fail("missing effect scope");
    effects.function = save->function;
    effects.statement = save->statement;
    effects.finally_depth = save->finally_depth;
    effects.atomic_depth = save->atomic_depth;
    effects.static_initializer = save->static_initializer;
    effects.saves = save->previous;
}

static void note_scoped_borrow(void) {
    if (!effects.function) return;
    Node *node = current_node();
    node->has_restricted_calls = effects.restricted = 1;
}

void sema_effects_begin_function(Function *function) {
    push_scope(function, NULL, 0, 0);
    visit_effect_function(function);
    if (function->scoped_borrow) note_scoped_borrow();
}

void sema_effects_end_function(void) {
    pop_scope();
}

void sema_effects_enter_function_scope(Function *function) {
    push_scope(function, NULL, 0, 0);
    visit_effect_function(function);
    if (function->scoped_borrow) note_scoped_borrow();
}

void sema_effects_leave_function_scope(void) {
    pop_scope();
}

void sema_effects_enter_static(Binding *field) {
    Function *getter = allocate(sizeof(*getter));
    getter->name = field->declaring_class->name;
    getter->type = VOID;
    getter->body = allocate(sizeof(*getter->body));
    getter->body->kind = BLOCK;
    getter->body->token = field->initializer ? field->initializer->token : getter->name;
    getter->body->range = field->initializer ? field->initializer->range : getter->name.range;
    push_scope(getter, getter->body, 1, 1);
}

void sema_effects_leave_static(void) {
    pop_scope();
}

void sema_effects_set_statement(Statement *statement) {
    effects.statement = statement;
}

void sema_effects_enter_finally(void) {
    ++effects.finally_depth;
}

void sema_effects_leave_finally(void) {
    --effects.finally_depth;
}

void sema_effects_enter_atomic(void) {
    ++effects.atomic_depth;
}

void sema_effects_leave_atomic(void) {
    --effects.atomic_depth;
}

void require_effect_region(const char *operation, int in_finally, int in_atomic, int in_static) {
    if (in_finally) fail("%s is not allowed in finally", operation);
    if (in_atomic)
        fail("%s is not allowed in %s", operation, in_static ? "static initialization" : "atomic blocks");
}

void sema_effects_suspension(const char *operation) {
    require_effect_region(operation, effects.finally_depth, effects.atomic_depth, effects.static_initializer);
    if (class_initializer(effects.function))
        fail("%s is not allowed in constructors", operation);
    if (effects.function)
        current_node()->operation = operation;
}

/* Unlike suspension, these effects are permitted in ordinary finalizers. */
void sema_effects_atomic_restriction(const char *operation) {
    require_effect_region(operation, 0, effects.atomic_depth, effects.static_initializer);
    if (effects.function)
        current_node()->atomic_restriction = operation;
}

void sema_effects_native(Function *function) {
    /* Synchronous managed entry cannot happen during cleanup, including
       through an ordinary function or callable invoked from finally. */
    if (function && reply_provider(function)) {
        if (effects.finally_depth)
            fail("c_reply is not allowed in finally");
        if (effects.function) current_node()->enters_reply = 1;
    }
    if (function && !function->atomic_safe)
        sema_effects_atomic_restriction(effect_format("native call '%s' without atomic_safe", function->name.text));
}

static Call *record_call(const char *name) {
    Node *node = current_node();
    Statement *site = effects.statement;
    Call **head = site ? &site->effect_calls : &node->initializers;
    Call *call = allocate(sizeof(*call));
    call->name = name;
    if (effects.finally_depth)
        call->cleanup = node->has_restricted_calls = effects.restricted = 1;
    if (effects.atomic_depth) {
        call->atomic = atomic_region();
        node->has_restricted_calls = effects.restricted = 1;
    }
    if (class_initializer(effects.function))
        node->has_restricted_calls = effects.restricted = 1;
    call->next = *head;
    return *head = call;
}

void sema_effects_call(Expression *result, Function *function, CallArgument *arguments) {
    if (function->external) {
        if (result && function->external_owned_result && meo_context->report) {
            Statement *site = effects.statement;
            int local = site && site->kind == OWN && site->runtime_type == RT_NATIVE_RESOURCE;
            int field = site && site->kind == ASSIGN && site->destination->kind == FIELD &&
                        site->value->kind == NEW_OBJECT && site->value->runtime_type == RT_NATIVE_RESOURCE;
            if ((!local && !field) || !site->value || site->value->arguments != result)
                fail("owned C pointer result requires a NativeResource constructor");
        }
        if (result) validate_external_call(result);
        sema_effects_native(function);
        return;
    }
    if (!effects.function) return;
    Call *call = record_call(function->name.text);
    call->direct = function;
    call->bound = arguments;
    if (result) {
        result->call_result = call;
        call->exact = result->exact_receiver;
        if (!function->virtual_root || call->exact)
            result->direct_call = function;
    }
}

void sema_effects_constructor_call(Expression *expression, Function *function,
                                   CallArgument *arguments) {
    if (function->external) {
        sema_effects_native(function);
        return;
    }
    if (!effects.function) return;
    Call *call = record_call(function->name.text);
    call->direct = function;
    call->bound = arguments;
    if (expression) expression->direct_call = function;
}

void sema_effects_callable(Expression *expression, StructType *signature) {
    if (!effects.function) return;
    Call *call = record_call(signature->name.text);
    call->indirect = expression;
    expression->call_result = call;
}

void sema_effects_task(Function *body) {
    if (!effects.function) return;
    if (body->isolate_body) {
        if (class_initializer(effects.function))
            fail("isolate creation is not allowed in constructors");
        /* Unmarked C calls also restrict atomic blocks, but remain legal in
           ordinary constructors. Keep this fact even if a helper does both. */
        current_node()->creates_isolate = 1;
        sema_effects_atomic_restriction("isolate creation");
    }
    Call *call = record_call(body->name.text);
    call->direct = body;
    call->launch = 1;
}

/* Only owning edges participate in destruction. Recursive fields and
   repeated element types need one visit per operation. */
typedef struct ReleaseVisit {
    Class *owner;
    struct ReleaseVisit *next;
} ReleaseVisit;

static Class *owned_element(Class *owner, int collection) {
    while (collection) {
        if (map_or_set_tag(collection)) {
            MapType *map = map_type(collection);
            if (!map || map->value != EMBEDDED) return NULL;
            owner = map->referent;
            collection = map->value_collection;
        } else if (nested_list(collection) && !weak_list(collection)) {
            collection = nested_list_child(collection);
        } else return collection == LIST_EMBED ? owner : NULL;
    }
    return owner;
}

typedef struct ReleaseQueue {
    ReleaseVisit *head, **tail;
} ReleaseQueue;

static void enqueue_release(ReleaseQueue *queue, Class *owner) {
    for (; owner; owner = owner->base) {
        if (!owner->fields) continue;
        for (ReleaseVisit *v = queue->head; v; v = v->next)
            if (v->owner == owner) return;
        ReleaseVisit *visit = allocate(sizeof(*visit));
        *visit = (ReleaseVisit){owner, NULL};
        *queue->tail = visit;
        queue->tail = &visit->next;
    }
}

static void enqueue_embedded(ReleaseQueue *queue, Class *owner, int collection) {
    Class *declared = owned_element(owner, collection);
    if (!declared) return;
    enqueue_release(queue, declared);
    /* A field or collection can own a concrete subclass. Its release
       contract follows its dynamic type even through a base-typed slot. */
    for (Class *c = meo_context->classes; c; c = c->next)
        if (c->base && is_subclass(c->base, declared))
            enqueue_release(queue, c);
}

void sema_effects_destroy(Class *owner, int collection, int exact) {
    ReleaseQueue queue = {0};
    queue.tail = &queue.head;
    if (exact) enqueue_release(&queue, owner);
    else enqueue_embedded(&queue, owner, collection);
    for (ReleaseVisit *v = queue.head; v; v = v->next) {
        for (Binding *field = v->owner->fields; field; field = field->next) {
            if (field->native_resource_release)
                sema_effects_native(field->native_resource_release);
            else if (field->type == EMBEDDED)
                enqueue_embedded(&queue, field->class_type, field->list_type);
        }
    }
}

/* Storing a view exposes it to callbacks. Direct calls can narrow this
   when the resolved target has a read-only contract. */
void expose_weak_source(Expression *value, Function *target) {
    if (!value || value->kind != VARIABLE) return;
    Binding *source = find_local(value->token.text);
    if (!source || source->type != OBJECT || !source->local_owner) return;
    source->local_owner->owner_exposed = 1;
    if (!target || !sema_reads_only(target))
        source->local_owner->callback_exposed = 1;
}

void sema_effects_builtin_method(Expression *expression) {
    Binding *receiver = lookup_binding(expression->left);
    if (receiver && (receiver->list_type || receiver->runtime_type)) {
        BuiltinMethod method = resolve_builtin_method(expression, receiver);
        if (method.operation == COLLECTION_CLEAR || method.operation == COLLECTION_REMOVE ||
            method.operation == COLLECTION_REMOVE_AT || method.operation == COLLECTION_REMOVE_ALL ||
            method.operation == COLLECTION_REPLACE)
            sema_effects_destroy(receiver->class_type, receiver->list_type, 0);
        if (method.operation == RUNTIME_WAIT)
            sema_effects_suspension(expression->token.text);
        if (receiver->runtime_type == RT_NATIVE_RESOURCE) {
            if (equal(expression->token.text, "close"))
                sema_effects_native(receiver->native_resource_release);
            else if (equal(expression->token.text, "waitReady") &&
                     expression->arguments && expression->arguments->kind == VARIABLE) {
                Function *adapter = meo_context->report && receiver->native_resource_release ?
                    resolve_resource_wait(expression, receiver, 0) : find_function(expression->arguments->token);
                if (adapter) sema_effects_native(adapter);
            }
        } else if (receiver->runtime_type == RT_NATIVE_CALLBACK &&
                   equal(expression->token.text, "close")) {
            sema_effects_native(receiver->native_resource_release);
        } else if (receiver->runtime_type == RT_NATIVE_BUFFER &&
                   equal(expression->token.text, "runAsync") &&
                   expression->arguments && expression->arguments->kind == VARIABLE) {
            Function *adapter = meo_context->report ? resolve_buffer_worker(expression, receiver).function :
                                find_function(expression->arguments->token);
            if (adapter) sema_effects_native(adapter);
        }
        return;
    }
    StructType *endpoint = struct_for_type(hint(expression->left));
    if (channel_blocks(endpoint, expression->token.text)) {
        if (effects.finally_depth)
            fail("blocking channel operations are not allowed in finally");
        sema_effects_suspension(expression->token.text);
    }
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

static void note_dispatch_target(Function *root, Function *target) {
    Node *node = node_for(root);
    node->dispatch = add(node->dispatch, target, NULL);
}

/* An instance method can replace a callback through this, or publish a
   weak alias. Only fresh unexposed owners qualify for field tracking. */
void expose_callback_receiver(Binding *receiver) {
    if (!receiver || !receiver->local_owner || !receiver->class_type ||
        receiver->type != OBJECT || receiver->local_owner->callback_exposed) return;
    for (Binding *field = receiver->class_type->fields; field; field = field->next) {
        StructType *type = struct_for_type(field->type);
        if (type && type->callable_type) {
            receiver->local_owner->callback_exposed = 1;
            return;
        }
    }
}

int sema_effects_exact_receiver(Expression *expression, Binding *receiver) {
    if (expression->base_call) return 1;
    /* A base-typed owner can dispatch to a suspending override. */
    return receiver->type == OBJECT && !receiver->static_member &&
           receiver->local_owner && receiver->local_owner->resource_class == receiver->class_type &&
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
int sema_resource_targets(Expression *e, Expression *arg, Function *indirect,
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

/* Diagnostic queries never lower bodies. Use the same dispatch facts and
   ownership analysis as emission, once all specializations are known. */
void sema_check_resource_flows(void) {
    for (EffectVisited *v = effects.visited; v; v = v->next) {
        Statement *body = v->function->body;
        if (body && body->kind == SUPER) body = body->next;
        if (body) check_resource_flow(v->function, body, sema_resource_targets);
    }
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
    i->enters_reply = node->enters_reply;
    i->creates_isolate = node->creates_isolate;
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
        return effect_format("%s.%s", e->left->token.text, e->token.text);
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
    const char *region = call->cleanup ? "finally" : call->atomic;
    if (!region && class_initializer(a->current->function))
        region = "constructors";
    if (region) {
        /* Implicit base construction has no statement of its own. */
        locate(a->site ? a->site->token : a->current->function->name);
        fail("call to '%s' may suspend via '%s' and is not allowed in %s",
             call->name, operation, region);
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

int sema_reads_only(Function *fn) {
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
        Target *targets = source ? read_local(env, effect_format("%s.%s", source, f->name)) : &unknown;
        inputs = variable(inputs, effect_format("%s.%s", name, f->name), targets);
    }
    return inputs;
}

static int weak_reader(Function *fn, Binding *p) {
    return p->type == WEAK && !p->list_type && p->class_type && sema_reads_only(fn);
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
    if (callee->creates_isolate) {
        if (class_initializer(a->current->function)) {
            locate(a->site ? a->site->token : a->current->function->name);
            fail("call to '%s' reaches isolate creation and is not allowed in constructors", call->name);
        }
        a->current->creates_isolate = 1;
    }
    if (callee->enters_reply) {
        if (call->cleanup) {
            locate(a->site->token);
            fail("call to '%s' reaches c_reply and is not allowed in finally", call->name);
        }
        a->current->enters_reply = 1;
    }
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

static void jump(Analysis *a, Statement *jump_stmt, Variable *env, Control *control) {
    StatementKind kind = jump_stmt->kind;
    /* Break/continue can cross finalizers that replace a callable. */
    for (Control *f = control; f; f = f->outer) {
        Statement *s = f->statement;
        if (s->kind == TRY) {
            if (!block(a, s->finally_body, env, f->outer)) return;
        } else if (jump_stmt->loop_label ? jump_stmt->loop_label == s->loop_label :
                   kind == BREAK || s->kind != SWITCH) {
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
            jump(a, s, env, control);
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
        int reply = i->enters_reply;
        int isolate = i->creates_isolate;
        Variable *env = copy_env(i->inputs);
        calls(a, env, NULL, i->function->suspension->initializers);
        block(a, i->function->body, env, NULL);
        if (returns != i->returns || operation != i->operation ||
            restriction != i->atomic_restriction || reply != i->enters_reply || isolate != i->creates_isolate)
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

static const char *effect_function_name(Function *function) {
    if (function->owner) return effect_format("%s.%s", function->owner->name.text, function->name.text);
    return function->name.text;
}

static void dump_targets(FILE *output, Target *set) {
    fputc('[', output);
    int first = 1;
    for (; set; set = set->next) {
        if (!set->function) continue;
        if (!first) fputc(',', output);
        first = 0;
        fputs(effect_function_name(set->function), output);
    }
    fputc(']', output);
}

static unsigned call_count(Call *call) {
    unsigned count = 0;
    for (; call; call = call->next) ++count;
    return count;
}

void sema_effects_dump(FILE *output, Function *function) {
    Node *node = function ? function->suspension : NULL;
    fprintf(output, "  effects operation=%s atomic=%s restricted=%d",
            node && node->operation ? node->operation : "none",
            node && node->atomic_restriction ? node->atomic_restriction : "none",
            node ? node->has_restricted_calls : 0);
    fputs(" direct=", output);
    dump_targets(output, node ? node->direct : NULL);
    fputs(" dispatch=", output);
    dump_targets(output, node ? node->dispatch : NULL);
    fputs(" closures=", output);
    dump_targets(output, node ? node->closures : NULL);
    fprintf(output, " initializer-calls=%u\n", call_count(node ? node->initializers : NULL));
}

void sema_effects_dump_calls(FILE *output, const char *indent, struct SuspensionCall *call) {
    for (; call; call = call->next)
        fprintf(output, "%s  call name=%s direct=%s indirect=%s launch=%d exact=%d cleanup=%d atomic=%s\n",
                indent, call->name ? call->name : "<unnamed>",
                call->direct ? effect_function_name(call->direct) : "-",
                call->indirect ? "expression" : "-", call->launch, call->exact, call->cleanup,
                call->atomic ? call->atomic : "none");
}

Function *sema_effects_expression_target(Expression *expression) {
    if (!expression) return NULL;
    if (expression->call_result && expression->call_result->direct)
        return expression->call_result->direct;
    return expression->direct_call;
}

static int valid_targets(Target *targets) {
    for (; targets; targets = targets->next)
        if (!targets->function) return 0;
    return 1;
}

static int valid_calls(Call *call) {
    for (; call; call = call->next) {
        if (!call->name && !call->direct && !call->indirect) return 0;
        if (!call->direct && !call->indirect) return 0;
    }
    return 1;
}

static int valid_effect_statements(Statement *statement) {
    for (; statement; statement = statement->next) {
        if (!valid_calls(statement->effect_calls)) return 0;
        if (!valid_effect_statements(statement->body) ||
            !valid_effect_statements(statement->alternative) ||
            !valid_effect_statements(statement->finally_body)) return 0;
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next)
            if (!valid_effect_statements(arm->body)) return 0;
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            if (!valid_effect_statements(clause->body)) return 0;
    }
    return 1;
}

int sema_effects_validate(Function *function) {
    Node *node = function ? function->suspension : NULL;
    if (node) {
        if (node->function != function ||
            !valid_targets(node->direct) || !valid_targets(node->dispatch) ||
            !valid_targets(node->closures) || !valid_calls(node->initializers)) return 0;
    }
    return valid_effect_statements(function ? function->body : NULL);
}

/* Discovery has sealed all generic bodies. Retain the exact same concrete
   targets for emission and suspension analysis, even for unrestricted calls. */
static void prepare_dispatch_targets(Function *root) {
    DispatchCase **tail = &root->dispatch_cases;
    *tail = NULL;
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        Function *method = method_at_arity(class_type, root->name.text, parameter_count(root));
        if (!method || method->static_method || method->abstract_method || class_type->interface_type)
            continue;
        if (root->generic_origin || root->owner->interface_type) {
            if (class_type->abstract_class || !reference_assignable(class_type, root->owner))
                continue;
            if (root->generic_origin) {
                method = generic_implementation(root, class_type);
                if (!method)
                    fail("missing generic dispatch specialization for '%s'", root->name.text);
            }
        } else if (method->owner != class_type || method->virtual_root != root) {
            continue;
        }
        *tail = allocate(sizeof **tail);
        **tail = (DispatchCase){class_type, method, NULL};
        tail = &(*tail)->next;
        note_dispatch_target(root, method);
    }
}

static void check_suspension(void) {
    if (!effects.restricted) return;
    Analysis a = {0};
    for (Node *n = effects.nodes; n; n = n->next)
        if (!unknown_inputs(n->function)) instance(&a, n->function, NULL);
    solve(&a);
    /* Also validate restricted calls in unreferenced functions. No call site supplies
       a proof about their callable parameters or captures. */
    for (Node *n = effects.nodes; n; n = n->next)
        if (n->has_restricted_calls && !n->instances)
            instance(&a, n->function, unknown_inputs(n->function));
    solve(&a);
    for (Node *n = effects.nodes; n; n = n->next)
        if (n->function->scoped_borrow)
            for (Instance *i = n->instances; i; i = i->next)
                if (i->operation) {
                    locate(n->function->name);
                    fail("%s borrow in '%s' may suspend via '%s'", n->function->scoped_borrow,
                         n->function->name.text, i->operation);
                }
}

void sema_effects_check(void) {
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                prepare_dispatch_targets(method);
    for (Function *function = meo_context->functions; function; function = function->next)
        if (function->generic_origin && function->virtual_root == function)
            prepare_dispatch_targets(function);
    check_suspension();
    sema_check_static_cycles();
    /* Generic instances and the complete virtual dispatch sets are now available. */
    for (EffectVisited *v = effects.visited; v; v = v->next)
        check_return_lifetime(v->function);
}
