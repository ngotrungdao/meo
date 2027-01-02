#include "sema_internal.h"
#include "core/suspension_graph.h"

/* An origin set describes all the owners a result could depend on.
   NULL means that some path is unknown (including static or unrelated
   storage). Slot zero belongs to the frame, one to this, then parameters
   in declaration order. There is no argument-count limit. */
typedef struct Origin {
    unsigned slot;
    struct Origin *next;
} Origin;

typedef struct {
    Origin *origin;
    Function *callable;
} LifetimeValue;

typedef struct ReturnLifetime {
    LifetimeValue result;
    Expression *expired;
    int seen, complete;
} ReturnLifetime;

typedef struct Local {
    BindingId id;
    LifetimeValue value;
    int owner;
    /* Track fresh, unaliased weak containers only. Keep separate key
       and value proofs. A missing proof after a write stays unknown. */
    int collection, populated;
    Origin *key, *item;
    struct Local *next;
} Local;

typedef struct {
    ReturnLifetime *summary;
    Local *locals;
    unsigned depth;
    int *switch_break;
} Frame;

static Origin *origin(unsigned slot, Origin *next) {
    Origin *o = allocate(sizeof(*o));
    *o = (Origin){slot, next};
    return o;
}

static Origin *alternatives(Origin *a, Origin *b) {
    if (!a || !b) return NULL;
    for (; b; b = b->next) {
        Origin *p = a;
        while (p && p->slot != b->slot) p = p->next;
        if (!p) a = origin(b->slot, a);
    }
    return a;
}

static LifetimeValue either(LifetimeValue a, LifetimeValue b) {
    return (LifetimeValue){alternatives(a.origin, b.origin), a.callable == b.callable ? a.callable : NULL};
}

static Local *bind_slot(Frame *f, BindingId id, LifetimeValue value) {
    Local *l = allocate(sizeof(*l));
    *l = (Local){.id = id, .value = value, .next = f->locals};
    return f->locals = l;
}

static Local *slot(Frame *f, Expression *e) {
    if (!e || e->kind != VARIABLE || !e->lifetime_id) return NULL;
    for (Local *l = f->locals; l; l = l->next)
        if (l->id == e->lifetime_id) return l;
    return NULL;
}

static Frame branch(Frame f) {
    Local **tail = &f.locals;
    for (Local *l = f.locals; l; l = l->next) {
        *tail = allocate(sizeof(*l));
        **tail = *l;
        tail = &(*tail)->next;
    }
    return f;
}

static void merge(Frame *f, Frame arm, int replace) {
    Local *b = arm.locals;
    for (Local *a = f->locals; a; a = a->next, b = b->next) {
        if (replace) {
            Local *next = a->next;
            *a = *b;
            a->next = next;
        } else {
            a->value = either(a->value, b->value);
            if (a->collection != b->collection || a->populated != b->populated)
                a->collection = 0;
            a->key = alternatives(a->key, b->key);
            a->item = alternatives(a->item, b->item);
        }
    }
}

/* A loop back edge or an exceptional exit can observe a partial set of
   stores. Retain the identity of roots, never a mutable slot's old proof. */
static void forget_mutable(Frame *f) {
    for (Local *l = f->locals; l; l = l->next) {
        if (!l->owner) l->value = (LifetimeValue){0};
        l->collection = 0;
    }
}

static LifetimeValue evaluate(Frame *f, Expression *e);
static ReturnLifetime *summarize(Function *fn, unsigned depth);

static LifetimeValue substitute(Function *fn, unsigned depth, Origin *receiver,
                                LifetimeValue *args, unsigned count) {
    ReturnLifetime *summary = summarize(fn, depth + 1);
    if (!summary || !summary->complete) return (LifetimeValue){0};
    LifetimeValue result = {NULL, summary->result.callable};
    for (Origin *o = summary->result.origin; o; o = o->next) {
        if (!o->slot || o->slot > count + 1) return (LifetimeValue){0};
        /* A callable parameter returned unchanged preserves both the
           receiver's origin and the concrete function, if known. */
        if (o->slot >= 2 && !o->next && o == summary->result.origin && fn->type != WEAK) {
            Binding *p = fn->parameters;
            for (unsigned i = 2; p && i < o->slot; ++i) p = p->next;
            if (p && p->type == fn->type) return args[o->slot - 2];
        }
        Origin *actual = o->slot == 1 ? receiver : args[o->slot - 2].origin;
        if (!actual) {
            result.origin = NULL;
            break;
        }
        result.origin = result.origin ? alternatives(result.origin, actual) : actual;
    }
    return result;
}

static LifetimeValue invoke(Frame *f, Expression *e, LifetimeValue receiver) {
    Call *call = e->call_result;
    Function *fn = call && call->direct ? call->direct : receiver.callable;
    unsigned count = 0;
    for (Expression *arg = e->arguments; arg; arg = arg->next) ++count;
    LifetimeValue *args = count ? allocate(count * sizeof(*args)) : NULL;
    unsigned i = 0;
    for (Expression *arg = e->arguments; arg; arg = arg->next, ++i) {
        unsigned pos = call && call->bound ? call->bound[i].index : i;
        LifetimeValue input = evaluate(f, arg);
        if (pos < count) args[pos] = input;
    }
    if (!fn || !call || call->launch) return (LifetimeValue){0};
    if (!fn->virtual_root || (call->direct && call->exact))
        return substitute(fn, f->depth, receiver.origin, args, count);
    Node *root = fn->virtual_root->suspension;
    LifetimeValue result = {0};
    for (Target *t = root ? root->dispatch : NULL; t; t = t->next) {
        LifetimeValue part = substitute(t->function, f->depth, receiver.origin, args, count);
        result = t == root->dispatch ? part : either(result, part);
    }
    return result;
}

static void insert(Local *l, LifetimeValue key, LifetimeValue item) {
    l->key = l->populated ? alternatives(l->key, key.origin) : key.origin;
    l->item = l->populated ? alternatives(l->item, item.origin) : item.origin;
    l->populated = 1;
}

static LifetimeValue evaluate(Frame *f, Expression *e) {
    if (!e) return (LifetimeValue){0};
    if (e->kind == VARIABLE) {
        Local *l = slot(f, e);
        /* A bare collection used as a value can be retained or mutated
           through an alias. Only direct operations below keep its proof. */
        if (l) {
            l->collection = 0;
            return l->value;
        }
        return (LifetimeValue){NULL, e->callable_target};
    }
    /* A literal's environment is created in this frame. The callable target
       and its owner origin are independent facts, including through joins. */
    if (e->kind == LAMBDA) return (LifetimeValue){origin(0, NULL), e->lambda};
    if (e->kind == CAST || e->kind == PROJECT_WEAK) return evaluate(f, e->left);
    if (e->kind == FIELD) {
        LifetimeValue base = evaluate(f, e->left);
        if (e->callable_target)
            return (LifetimeValue){e->callable_target->static_method ? NULL : base.origin, e->callable_target};
        return (LifetimeValue){e->lifetime_embedded ? base.origin : NULL, NULL};
    }
    Local *l = slot(f, e->left);
    if (e->kind == INDEX) {
        LifetimeValue base = l ? l->value : evaluate(f, e->left);
        evaluate(f, e->right);
        if (e->lifetime_embedded) return (LifetimeValue){base.origin, NULL};
        return (LifetimeValue){l && l->collection ? l->item : NULL, NULL};
    }
    if (e->kind == METHOD && l && l->collection) {
        Expression *a = e->arguments;
        MapType *map = map_type(l->collection);
        if (a && equal(e->token.text, map && map->value != VOID ? "insert" : "add")) {
            LifetimeValue first = evaluate(f, a);
            LifetimeValue second = evaluate(f, a->next);
            if (l->collection) insert(l, map ? first : (LifetimeValue){0}, map ? second : first);
            return (LifetimeValue){0};
        }
        if (!a && (equal(e->token.text, "count") || equal(e->token.text, "isEmpty")))
            return (LifetimeValue){0};
        /* Removal, swaps and every other unmodelled operation lose the proof. */
        l->collection = 0;
    }
    LifetimeValue left = evaluate(f, e->left);
    if (e->kind == METHOD || e->kind == CALL) return invoke(f, e, left);
    if (e->kind == SWITCH_EXPRESSION) {
        LifetimeValue result = {0};
        for (SwitchArm *a = e->switch_arms; a; a = a->next) {
            Frame arm = branch(*f);
            LifetimeValue v = evaluate(&arm, a->result);
            result = a == e->switch_arms ? v : either(result, v);
            merge(f, arm, 0);
        }
        return result;
    }
    if (e->kind == BINARY && (short_circuit(e) || equal(e->token.text, "??"))) {
        Frame arm = branch(*f);
        LifetimeValue right = evaluate(&arm, e->right);
        merge(f, arm, 0);
        return e->coalesce_throw_line ? left : either(left, right);
    }
    evaluate(f, e->right);
    for (Expression *a = e->arguments; a; a = a->next) evaluate(f, a);
    return (LifetimeValue){0};
}

static void store(Frame *f, Statement *s) {
    Expression *dest = s->destination;
    Local *container = dest->kind == INDEX ? slot(f, dest->left) : NULL;
    if (container && container->collection) {
        LifetimeValue key = evaluate(f, dest->right);
        LifetimeValue item = evaluate(f, s->value);
        /* An indexed list write replaces a slot. Map assignment can also
           insert. Joining with all old origins never assumes which key won. */
        if (map_type(container->collection)) insert(container, key, item);
        else container->collection = 0;
        return;
    }
    Local *l = slot(f, dest);
    if (!l) evaluate(f, dest);
    LifetimeValue v = evaluate(f, s->value);
    if (l && !l->owner) l->value = s->assign_if_absent ? either(l->value, v) : v;
}

static int sequence(Frame *f, Statement *body) {
    Local *outer = f->locals;
    int next = 1;
    for (Statement *s = body; s && next; s = s->next) {
        if (s->kind == ASSIGN) {
            store(f, s);
            continue;
        }
        if (s->kind == FOR_IN || s->kind == WHILE) {
            Local *source = s->kind == FOR_IN ? slot(f, s->value) : NULL;
            Origin *first = NULL, *second = NULL;
            /* A direct return cannot see a previous iteration's mutations. */
            if (source && source->collection && s->body && s->body->kind == RETURN) {
                first = map_type(source->collection) ? source->key : source->item;
                second = source->item;
            }
            forget_mutable(f);
            evaluate(f, s->value);
            Local *before = f->locals;
            if (first) bind_slot(f, &s->token, (LifetimeValue){first, NULL});
            if (second) bind_slot(f, &s->iteration_value, (LifetimeValue){second, NULL});
            sequence(f, s->body);
            f->locals = before;
            forget_mutable(f);
            continue;
        }
        LifetimeValue value = evaluate(f, s->value);
        switch (s->kind) {
        case OWN: {
            Local *l = bind_slot(f, &s->token, (LifetimeValue){origin(0, NULL), value.callable});
            l->owner = 1;
            evaluate(f, s->copy_fallback);
            if (s->list_type && s->list_constructor && !s->copy_constructor) {
                MapType *map = map_type(s->list_type);
                if (map ? map->key == WEAK || map->value == WEAK : weak_list(s->list_type))
                    l->collection = s->list_type;
            }
            break;
        }
        case DECLARE: case OBSERVE:
            bind_slot(f, &s->token, value);
            break;
        case RETURN: {
            ReturnLifetime *summary = f->summary;
            if (value.origin && !value.origin->slot && !value.origin->next && !summary->expired)
                summary->expired = s->value;
            summary->result = summary->seen ? either(summary->result, value) : value;
            summary->seen = 1;
            next = 0;
            break;
        }
        case IF: {
            Frame yes = branch(*f);
            int then_next = sequence(&yes, s->body);
            int else_next = sequence(f, s->alternative);
            if (then_next) merge(f, yes, !else_next);
            next = then_next || else_next;
            break;
        }
        case SWITCH: {
            Frame input = branch(*f);
            int has_default = 0, interrupted = 0;
            next = 0;
            for (SwitchArm *a = s->switch_arms; a; a = a->next) {
                Frame arm = branch(input);
                arm.switch_break = &interrupted;
                if (!a->pattern || a->pattern->kind == SWITCH_DEFAULT) has_default = 1;
                if (sequence(&arm, a->body)) {
                    merge(f, arm, !next);
                    next = 1;
                }
            }
            if (!has_default) {
                merge(f, input, !next);
                next = 1;
            }
            /* A nested break can pass through cleanup and skip stores
               on the normal arm exit. Never reuse pre-break slot facts. */
            if (interrupted) {
                forget_mutable(f);
                next = 1;
            }
            break;
        }
        case BLOCK:
            next = sequence(f, s->body);
            break;
        case TRY:
            sequence(f, s->body);
            for (CatchClause *c = s->catches; c; c = c->next) {
                forget_mutable(f);
                sequence(f, c->body);
            }
            forget_mutable(f);
            sequence(f, s->finally_body);
            forget_mutable(f);
            break;
        case BREAK:
            if (f->switch_break) *f->switch_break = 1;
            next = 0;
            break;
        case THROW: case RETHROW: case CONTINUE:
            next = 0;
            break;
        default:
            break;
        }
    }
    f->locals = outer;
    return next;
}

static ReturnLifetime *summarize(Function *fn, unsigned depth) {
    if (!fn || !fn->body || fn->generic_template || fn->external) return NULL;
    if (fn->return_lifetime) return fn->return_lifetime;
    StructType *type = struct_for_type(fn->type);
    if (fn->type != WEAK && !(type && type->callable_type)) return NULL;
    /* An unfinished summary denotes recursion. Bound the native stack for
       very long call chains. Neither case supplies a proof. */
    if (depth >= 64) return NULL;
    ReturnLifetime *summary = allocate(sizeof(*summary));
    *summary = (ReturnLifetime){0};
    fn->return_lifetime = summary;
    Frame f = {.summary = summary, .depth = depth};
    if (fn->owner && !fn->static_method) bind_slot(&f, fn, (LifetimeValue){origin(1, NULL), NULL});
    unsigned slot_index = 2;
    for (Binding *p = fn->parameters; p; p = p->next)
        bind_slot(&f, p, (LifetimeValue){origin(slot_index++, NULL), NULL});
    sequence(&f, fn->body);
    summary->complete = 1;
    return summary;
}

static void expired_return(Expression *value, Type result) {
    locate(value->token);
    fail("cannot return a %s whose owner expires on return",
         result == WEAK ? "weak reference" : "callable");
}

void check_local_return(Expression *value, Type result) {
    StructType *signature = struct_for_type(result);
    if ((result == WEAK || (signature && signature->callable_type)) && flow_local_target(value))
        expired_return(value, result);
}

void check_return_lifetime(Function *function) {
    ReturnLifetime *summary = summarize(function, 0);
    if (summary && summary->expired) expired_return(summary->expired, function->type);
}

/* Wrapper shape is used for trace attribution and borrow analysis only.
   A package method always retains its open failure set in flow analysis. */
int default_throw_wrapper(Function *fn) {
    Module *module = fn && fn->name.unit ? token_module(fn->name) : NULL;
    Statement *body = fn ? fn->body : NULL;
    return module && module->default_provider && fn->exported && !fn->owner &&
        !fn->struct_owner && fn->parameters && !fn->parameters->next &&
        fn->parameters->type == TEXT && body && !body->next && body->kind == RETURN &&
        body->value && body->value->coalesce_throw_line;
}

/* A single string argument can stay borrowed through a scalar adapter
   when every statement is a local initializer, guard or return. Exclude
   stores, captures, control transfers and calls with unproved effects. */
static int scalar_adapter_expression(Expression *expr, const char *parameter) {
    for (; expr; expr = expr->next) {
        if (expr->kind == VARIABLE && equal(expr->token.text, parameter)) return 0;
        if (expr->kind == LITERAL && expr->token.kind == TEMPLATE) return 0;
        if (expr->kind == CALL && find_struct(expr->token)) {
            if (!scalar_adapter_expression(expr->arguments, parameter)) return 0;
            continue;
        }
        if (expr->kind != VARIABLE && expr->kind != LITERAL &&
            expr->kind != BINARY && expr->kind != METHOD) return 0;
        if (!scalar_adapter_expression(expr->left, parameter) ||
            !scalar_adapter_expression(expr->right, parameter) ||
            !scalar_adapter_expression(expr->arguments, parameter)) return 0;
    }
    return 1;
}

static int scalar_adapter(Function *fn) {
    Binding *p = fn->parameters;
    if (!p || p->next || p->type != TEXT || fn->owner || fn->struct_owner ||
        fn->closure_invoke || fn->task_body || !fn->body) return 0;
    Statement *first = fn->body;
    if (default_throw_wrapper(fn)) {
        Expression *call = first->value->left, *error = first->value->right;
        if (!error || error->kind != CALL || error->arguments || !call ||
            call->kind != CALL || !call->arguments || call->arguments->next ||
            call->arguments->kind != VARIABLE || !equal(call->arguments->token.text, p->name))
            return 0;
        Function *target = find_function(call->token);
        return target && has_nullable_storage(target->type) && target->body &&
            target->body->kind == DECLARE && scalar_adapter(target);
    }
    if (first->kind != DECLARE || first->type != TYPE_UINT8 || !first->value ||
        first->value->kind != LITERAL || first->value->token.kind == TEMPLATE) return 0;
    /* Both adapter forms consume the string in the first native call.
       A result record may stage the scalar outside the unsafe block. */
    Statement *block = first->next;
    int staged = block && block->kind == DECLARE && !block->value;
    if (staged) block = block->next;
    if (!block || block->kind != BLOCK || !block->unsafe_block) return 0;
    Statement *value = block->body;
    if (!value || !value->value || value->value->kind != CALL) return 0;
    if (staged) {
        if (value->kind != ASSIGN || value->next || value->assign_if_absent ||
            !value->destination || value->destination->kind != VARIABLE ||
            !equal(value->destination->token.text, first->next->token.text) ||
            equal(value->destination->token.text, p->name)) return 0;
    } else if (value->kind != DECLARE || block->next) return 0;
    Function *native = find_function(value->value->token);
    Expression *arg = value->value->arguments;
    if (!native || !native->external || !native->atomic_safe || !native->parameters ||
        native->parameters->type != TEXT || !arg || arg->kind != VARIABLE ||
        !equal(arg->token.text, p->name) || !arg->next || arg->next->next ||
        arg->next->kind != VARIABLE || !equal(arg->next->token.text, first->token.text))
        return 0;
    Statement *guard = staged ? block->next : value->next;
    if (staged) {
        if (guard && guard->kind == DECLARE) {
            if (!scalar_adapter_expression(guard->value, p->name)) return 0;
            guard = guard->next;
        }
        if (guard && guard->kind == IF) {
            Statement *write = guard->body;
            if (guard->alternative || !write || write->next || write->kind != ASSIGN ||
                !write->destination || write->destination->kind != VARIABLE ||
                !equal(write->destination->token.text, first->token.text) ||
                !scalar_adapter_expression(guard->value, p->name) ||
                !scalar_adapter_expression(write->value, p->name)) return 0;
            guard = guard->next;
        }
        return guard && guard->kind == RETURN && !guard->next &&
               scalar_adapter_expression(guard->value, p->name);
    }
    return guard && guard->kind == IF && !guard->alternative && guard->body &&
        !guard->body->next && (guard->body->kind == RETURN || guard->body->kind == THROW) && guard->next &&
        guard->next->kind == RETURN && !guard->next->next &&
        scalar_adapter_expression(guard->value, p->name) &&
        scalar_adapter_expression(guard->body->value, p->name) &&
        scalar_adapter_expression(guard->next->value, p->name);
}

/* A single synchronous forwarder cannot assign, retain or release its
   parameters. The caller owns every string until the native call returns. */
int forwards_string_views(Function *function) {
    if (scalar_adapter(function)) return 1;
    Statement *block = function->body;
    if (!block || block->next || block->kind != BLOCK || !block->unsafe_block ||
        function->owner || function->struct_owner || function->task_body ||
        function->closure_invoke || !function->parameters) return 0;
    Statement *ret = block->body;
    if (!ret || ret->next || ret->kind != RETURN || !ret->value ||
        ret->value->kind != CALL || ret->value->type_arguments) return 0;
    Function *target = find_function(ret->value->token);
    if (!target || !target->external || !target->atomic_safe) return 0;
    Expression *arg = ret->value->arguments;
    Binding *native = target->parameters;
    if (function->parameters->type != TEXT) return 0;
    for (Binding *p = function->parameters; p; p = p->next) {
        if ((p->type != TEXT && p->type != INTEGER) || !native ||
            native->type != p->type || native->native_pointer || native->native_erased_pointer || !arg ||
            arg->kind != VARIABLE || arg->argument_label ||
            !equal(p->name, arg->token.text)) return 0;
        arg = arg->next;
        native = native->next;
    }
    return !arg && !native;
}
