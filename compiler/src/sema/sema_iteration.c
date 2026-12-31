#include "sema_internal.h"
#include "flow.h"

static Function *operation(Class *cursor, const char *name) {
    Function *method = method_at_arity(cursor, name, 0);
    if (!method || method->parameters || method->static_method || method->protected_member ||
        method->abstract_method || method->generic_template)
        fail("iterator '%s' requires a public parameterless instance method %s()", cursor->name.text, name);
    return method;
}

static int collection_value(Type type) {
    StructType *item = struct_for_type(base_value_type(type));
    return type != VOID && type != OBJECT && type != EMBEDDED && !is_native_pointer(type) &&
           !(item && (item->native_struct || item->contains_native_pointer));
}

static int readable_result(Function *method) {
    return !method->result_release && !method->native_result_release.text && collection_value(method->type);
}

void validate_iterator(Class *source) {
    locate(source->iterator_name);
    Class *cursor = require_class(source->iterator_name);
    require_concrete(cursor);
    Function *ctor = cursor->constructor;
    while (ctor && parameter_count(ctor) != 1) ctor = ctor->next_constructor;
    Binding *arg = ctor ? ctor->parameters : NULL;
    if (!arg || arg->next || arg->type != WEAK || arg->list_type || arg->class_type != source ||
        arg->named_parameter || resource_borrowed(arg))
        fail("iterator '%s' requires one weak constructor parameter of type '%s'",
             cursor->name.text, source->name.text);
    if (operation(cursor, "moveNext")->type != BOOL)
        fail("iterator moveNext() must return bool");
    if (!readable_result(operation(cursor, "current")))
        fail("iterator current() must return a value or weak object");
    if (find_method(cursor, "currentValue") && !readable_result(operation(cursor, "currentValue")))
        fail("iterator currentValue() must return a value or weak object");
}

/* An explicit clause wins. Otherwise use a unique interface contract. */
static int declares_protocol(Class *type, int indexed) {
    return indexed ? type->indexed : type->iterator_name.text != NULL;
}

static Class *collection_contract(Class *source, int indexed) {
    for (Class *c = source; c; c = c->base)
        if (declares_protocol(c, indexed)) return c;
    Class *selected = NULL;
    for (Class *c = source; c; c = c->base) {
        for (InterfaceLink *link = c->interfaces; link; link = link->next) {
            if (!declares_protocol(link->type, indexed)) continue;
            if (selected && selected != link->type)
                fail("ambiguous %s interfaces on '%s'", indexed ? "indexed" : "iterable", source->name.text);
            selected = link->type;
        }
    }
    return selected;
}

static int index_parameter(Binding *p) {
    return p && !p->named_parameter && !p->resource_mode && !p->list_type && collection_value(p->type);
}

static int index_method(Function *method) {
    return method && !method->protected_member && !method->static_method && !method->generic_template;
}

void validate_indexed(Class *source) {
    locate(source->name);
    Function *get = method_at_arity(source, "get", 1);
    Function *set = method_at_arity(source, "set", 2);
    if (!index_method(get) || !index_parameter(get->parameters) || get->parameters->next ||
        !readable_result(get))
        fail("indexed '%s' requires a public get(key) returning a value or weak object", source->name.text);
    if (!set) return;
    Binding *key = set->parameters;
    Binding *value = key ? key->next : NULL;
    if (!index_method(set) || set->type != VOID || !index_parameter(key) ||
        !index_parameter(value) || value->next || key->type != get->parameters->type ||
        key->class_type != get->parameters->class_type || value->type != get->type ||
        value->class_type != weak_result_class(get))
        fail("indexed set(key, value) must be public, return void and match get(key)");
}

/* Resolve against the declared view before choosing the implementation.
   A read-only interface never gains writes from its concrete receiver. */
Function *index_accessor(Expression *e, Binding *receiver, int write) {
    if (receiver->list_type || receiver->runtime_type) return NULL;
    locate(e->token);
    Class *contract = collection_contract(receiver->class_type, 1);
    if (!contract) fail("user-defined indexing requires an explicit indexed clause");
    if (write && !method_at_arity(contract, "set", 2))
        fail("indexed source is read-only");
    Expression call = *e;
    call.kind = METHOD;
    call.token.text = write ? "set" : "get";
    Expression args[2] = {0};
    if (write) args[0].next = &args[1];
    call.arguments = args;
    return resolve_method(&call, receiver);
}

static Type iteration_slot(CollectionMember item) {
    return item.type == EMBEDDED ? WEAK : item.type;
}

/* Discovery and generic constraints share source selection. Keep the
   stored member kind until binding so lowering can distinguish owners. */
static CollectionShape iteration_shape(int tag, RuntimeType runtime, Class *source, Class **contract) {
    *contract = NULL;
    ReferenceTraits traits = reference_traits(tag, runtime);
    if (traits.capabilities & REF_ITERATE) return collection_shape(tag, source);
    if (traits.kind != REF_UNTAGGED)
        fail("%s iteration is not supported", traits.name);
    *contract = collection_contract(source, 0);
    if (!*contract) return (CollectionShape){0};
    Class *cursor = require_class((*contract)->iterator_name);
    CollectionShape shape = {"Iterator", find_method(cursor, "currentValue") ? 2u : 1u, {{0}}};
    for (unsigned i = 0; i < shape.count; ++i) {
        Function *method = operation(cursor, i ? "currentValue" : "current");
        shape.members[i] = (CollectionMember){method->type, 0, weak_result_class(method)};
    }
    return shape;
}

CollectionShape iterable_shape(int tag, Class *source, unsigned count) {
    Class *contract;
    CollectionShape shape = iteration_shape(tag, RT_NONE, source, &contract);
    if (!shape.count)
        fail("%s", tag ? "expected an iterable collection" : "source does not satisfy iterable constraint");
    if (shape.count < count)
        fail("two iterable elements require a map or paired cursor");
    shape.count = count;
    for (unsigned i = 0; i < count; ++i) {
        if (shape.members[i].child) fail("nested collections cannot be generic iteration elements");
        shape.members[i].type = iteration_slot(shape.members[i]);
    }
    return shape;
}

static Token at(Token location, const char *text) {
    return (Token){NAME, text, location.line, location.path, location.unit, .range = location.range};
}

static Expression *expr(ExpressionKind kind, Token token, Expression *left, Expression *right) {
    Expression *e = allocate(sizeof(*e));
    *e = (Expression){.kind = kind, .token = token, .left = left, .right = right, .range = token.range};
    return e;
}

static Expression *read_slot(Token slot) {
    return expr(VARIABLE, slot, NULL, NULL);
}

static Expression *source_test(Token slot, const char *op) {
    Expression *test = expr(BINARY, at(slot, op), read_slot(slot), expr(LITERAL, at(slot, "null"), NULL, NULL));
    test->iterator_check = 1;
    return test;
}

static Statement *statement(StatementKind kind, Token token, Expression *value) {
    Statement *s = allocate(sizeof(*s));
    *s = (Statement){.kind = kind, .token = token, .value = value, .range = token.range};
    return s;
}

/* Use the existing reference-free value check for nested struct copies.
   Managed strings are independent values even though they need cleanup. */
static int snapshot_data(Type type) {
    StructType *value = struct_for_type(base_value_type(type));
    return snapshot_value(type) || (value && task_result_supported(value, 1));
}

/* Check each (body, exact cursor) pair once. A NULL cursor denotes a
   free function or a weak receiver whose state must not be inspected. */
typedef struct SnapshotCall {
    Function *fn;
    Class *cursor;
    struct SnapshotCall *next;
} SnapshotCall;

typedef struct SnapshotScope {
    SnapshotCall **calls;
    int check_errors;
    int *failed;
    CatchClause *handlers;
    Class *cursor;
    Function *function;
    Statement *first, *at;
    const struct SnapshotScope *outer;
} SnapshotScope;

static int snapshot_local(const SnapshotScope *scope, const char *name) {
    for (Binding *p = scope->function->parameters; p; p = p->next)
        if (equal(p->name, name)) return 1;
    for (; scope; scope = scope->outer)
        for (Statement *s = scope->first; s != scope->at; s = s->next)
            if (s->kind == DECLARE && equal(s->token.text, name)) return 1;
    return 0;
}

static int snapshot_enqueue(SnapshotCall **calls, Function *fn, Class *cursor) {
    if (!fn || fn->external || fn->abstract_method || fn->static_method ||
        fn->generic_template || fn->generic_origin || fn->captures || !fn->body) return 0;
    for (SnapshotCall *c = *calls; c; c = c->next)
        if (c->fn == fn && c->cursor == cursor) return 1;
    SnapshotCall *call = allocate(sizeof(*call));
    *call = (SnapshotCall){fn, cursor, *calls};
    *calls = call;
    return 1;
}

static int is_this(Expression *e) {
    return e->kind == VARIABLE && equal(e->token.text, "this");
}

static Binding *cursor_field(const SnapshotScope *scope, Expression *e) {
    return scope->cursor && e->kind == FIELD && is_this(e->left)
           ? find_field(scope->cursor, e->token.text) : NULL;
}

static Class *weak_view(const SnapshotScope *scope, Expression *e) {
    Binding *f = cursor_field(scope, e);
    return f && f->type == WEAK && !f->list_type && !f->runtime_type ? f->class_type : NULL;
}

/* A read can run a lazy initializer. Only plain values with no possible
   later store qualify, even if a store is in a different module. */
static int stable_static(Expression *e) {
    if (e->left->token.generic_type) return 0;
    Binding *field = find_static_field(find_class(e->left->token), e->token.text);
    if (!field || !snapshot_value(field->type)) return 0;
    Expression *init = field->initializer;
    if (init && (init->kind != LITERAL || init->token.kind == TEMPLATE)) return 0;
    for (Module *m = first_module(); m; m = m->next)
        for (FieldWrite *w = m->field_writes; w; w = w->next) {
            Expression *target = w->target;
            if (!equal(target->token.text, field->name)) continue;
            Token owner = target->left->token;
            if (owner.generic_type || find_static_field(find_class(owner), field->name) == field)
                return 0;
        }
    return 1;
}

static int snapshot_dispatch(const SnapshotScope *scope, Expression *e) {
    if (is_this(e->left) && scope->cursor)
        return snapshot_enqueue(scope->calls, method_at_arity(scope->cursor, e->token.text, call_arity(e->arguments)), scope->cursor);
    Class *view = weak_view(scope, e->left);
    if (!view) return 0;
    /* Include every concrete target. Discovery may add implementations,
       so generated steps retain the receiver, never a provisional answer. */
    int found = 0;
    for (Class *type = meo_context->classes; type; type = type->next) {
        if (type->abstract_class || type->interface_type || !reference_assignable(type, view)) continue;
        if (!snapshot_enqueue(scope->calls, method_at_arity(type, e->token.text, call_arity(e->arguments)), NULL)) return 0;
        found = 1;
    }
    return found;
}

static int snapshot_expression(const SnapshotScope *scope, Expression *e) {
    if (scope->check_errors && e->coalesce_throw_line) return 0;
    switch (e->kind) {
    case LITERAL: return e->token.kind != TEMPLATE;
    case VARIABLE: return snapshot_local(scope, e->token.text);
    case FIELD: {
        if (is_this(e->left)) {
            Binding *field = cursor_field(scope, e);
            return field && snapshot_data(field->type);
        }
        if (e->left->kind == VARIABLE && !snapshot_local(scope, e->left->token.text))
            return !scope->check_errors && stable_static(e);
        return !scope->check_errors && snapshot_expression(scope, e->left);
    }
    case NEGATE: case LOGICAL_NOT:
        return snapshot_expression(scope, e->left);
    case BINARY:
        if (equal(e->token.text, "==") || equal(e->token.text, "!=")) {
            if ((is_null_literal(e->left) && weak_view(scope, e->right)) ||
                (is_null_literal(e->right) && weak_view(scope, e->left))) return 1;
        }
        return snapshot_expression(scope, e->left) && snapshot_expression(scope, e->right);
    case CALL: case METHOD:
        if (!e->left || e->type_arguments || e->left->type_arguments ||
            e->specialization || e->left->specialization) return 0;
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            if (!snapshot_expression(scope, arg)) return 0;
        if (e->kind == METHOD) return snapshot_dispatch(scope, e);
        if (e->left->kind != VARIABLE || snapshot_local(scope, e->left->token.text) ||
            find_struct(e->left->token)) return 0;
        return snapshot_enqueue(scope->calls, find_function_call(e), NULL);
    default: return 0;
    }
}

/* Reachability is the only path fact needed here. Helper dependencies
   and unsupported operations accumulate across all reachable branches. */
static int same_reachability(void *to, const void *from, size_t width) {
    (void)to; (void)from; (void)width;
    return 0;
}

static FlowPath cursor_expression(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    SnapshotScope *scope = a->context;
    if (!snapshot_expression(scope, e)) *scope->failed = 1;
    /* Staging can allocate. Finally must also run on exceptional exits. */
    flow_join(a, errors, path);
    return path;
}

static FlowTest cursor_condition(FlowAnalysis *a, FlowPath path, Expression *e, FlowPath *errors) {
    cursor_expression(a, path, e, errors);
    return (FlowTest){path, path};
}

static FlowPath cursor_statement(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    SnapshotScope *scope = a->context;
    int allowed = s->kind == INVOKE || (s->kind == DECLARE && snapshot_data(s->type)) ||
                  (s->kind == ASSIGN && snapshot_expression(scope, s->destination));
    if (!allowed || !s->value) *scope->failed = 1;
    else cursor_expression(a, path, s->value, errors);
    scope->at = s->next;
    return path;
}

static void cursor_scope(FlowAnalysis *a, FlowPath path, Statement *body, FlowExits *out,
                         FlowScope region) {
    SnapshotScope *parent = a->context;
    SnapshotScope local = *parent;
    local.outer = parent;
    local.first = local.at = body;
    local.handlers = NULL;
    if (region.pattern && region.pattern->constant &&
        !snapshot_expression(parent, region.pattern->constant)) *local.failed = 1;
    for (Statement *s = body; s; s = s->next) {
        /* Entering another protocol would require a separate cursor graph.
           Keep the mutation proof restricted to its original syntax. */
        if (s->kind == FOR_IN || (!local.check_errors && s->kind != DECLARE &&
            s->kind != ASSIGN && s->kind != INVOKE && s->kind != RETURN && s->kind != IF)) {
            *local.failed = 1;
            return;
        }
    }
    a->context = &local;
    flow_sequence(a, path, body, out);
    a->context = parent;
}

static void cursor_raise(FlowAnalysis *a, FlowPath path, Statement *s, FlowPath *errors) {
    SnapshotScope *scope = a->context;
    Expression *e = s->value;
    if (s->kind == THROW && e && e->kind == CALL && !e->arguments) {
        StructType *type = find_struct(e->token);
        if (type && type->exception_type) {
            for (const SnapshotScope *p = scope; p; p = p->outer)
                for (CatchClause *c = p->handlers; c; c = c->next)
                    if (c->catch_all || find_struct(c->type_name) == type) {
                        flow_join(a, errors, path);
                        return;
                    }
        }
    }
    *scope->failed = 1;
}

static void cursor_protect(FlowAnalysis *a, FlowPath entry, Statement *s,
                           FlowExits *paths, FlowPath *errors) {
    SnapshotScope *scope = a->context;
    scope->handlers = s->catches;
    flow_block(a, entry, s->body, paths);
    scope->handlers = NULL;
    /* Check handlers even when only an implicit allocation can reach them.
       The enclosing flow walker applies finally to every outgoing route. */
    for (CatchClause *c = s->catches; c; c = c->next)
        flow_block(a, entry, c->body, paths);
    (void)errors;
}

static int snapshot_body(SnapshotScope scope, Statement *body) {
    int failed = 0, reachable = 1;
    scope.failed = &failed;
    FlowAnalysis analysis = {
        .context = &scope, .width = sizeof(reachable), .merge = same_reachability,
        .expression = cursor_expression, .condition = cursor_condition,
        .statement = cursor_statement, .scope = cursor_scope,
        .raise = cursor_raise, .protect = cursor_protect
    };
    FlowExits exits = {0};
    flow_block(&analysis, &reachable, body, &exits);
    return !failed;
}

/* Both proofs walk the same closed group of helpers. A snapshot may
   still throw (for instance a lazy static read). Never reuse that result
   as an exception proof or publish partial success for recursive calls. */
static int check_cursor(Class *cursor, int check_errors) {
    SnapshotCall *calls = NULL;
    if (!snapshot_enqueue(&calls, operation(cursor, "moveNext"), cursor) ||
        !snapshot_enqueue(&calls, operation(cursor, "current"), cursor)) return 0;
    SnapshotCall *checked = NULL;
    while (checked != calls) {
        SnapshotCall *batch = calls;
        for (SnapshotCall *c = batch; c != checked; c = c->next) {
            Function *fn = c->fn;
            if (fn->type != VOID && !snapshot_data(fn->type)) return 0;
            for (Binding *p = fn->parameters; p; p = p->next)
                if (!snapshot_data(p->type) || (check_errors && p->named_parameter)) return 0;
            SnapshotScope scope = {.check_errors = check_errors, .calls = &calls, .cursor = c->cursor, .function = fn};
            if (!snapshot_body(scope, fn->body)) return 0;
        }
        checked = batch;
    }
    return 1;
}

int cursor_allocation_only(Class *cursor) {
    if (!cursor->cursor_effect)
        cursor->cursor_effect = check_cursor(cursor, 1) ? 1 : -1;
    if (cursor->cursor_effect > 0 && meo_context->report && meo_context->effect_discovery &&
        meo_context->semantic_function) {
        CursorProof *head = meo_context->cursor_proofs;
        Function *fn = meo_context->semantic_function;
        for (CursorProof *p = head; p && p->function == fn; p = p->next)
            if (p->cursor == cursor) return 1;
        CursorProof *proof = allocate(sizeof(*proof));
        *proof = (CursorProof){cursor, fn, head};
        meo_context->cursor_proofs = proof;
    }
    return cursor->cursor_effect > 0;
}

int snapshot_cursor(Class *cursor) {
    if (!cursor->snapshot_proof)
        cursor->snapshot_proof = check_cursor(cursor, 0) ? 1 : -1;
    return cursor->snapshot_proof > 0;
}

/* Build ordinary scoped statements before sealing specializations. This
   gives implicit calls the same cleanup, dispatch and suspension checks
   as written calls. Hidden names cannot be spelled by source programs. */
static void expand_iteration(Statement *loop, Class *contract, unsigned id) {
    Token site = loop->token;
    char *source_name = allocate(32), *cursor_name = allocate(32);
    snprintf(source_name, 32, "w_<iteration%u>", id);
    snprintf(cursor_name, 32, "s_<iteration%u>", id);
    Token source = at(site, source_name), cursor = at(site, cursor_name);
    Statement *observe = statement(OBSERVE, source, loop->value);
    observe->class_name = contract->name;
    int paired = loop->iteration_value.text != NULL;
    observe->iterator_source = paired ? ITERATION_PAIRED : ITERATION_SOURCE;
    Statement *guard = statement(IF, site, source_test(source, "!="));
    observe->next = guard;
    Expression *init = expr(NEW_OBJECT, contract->iterator_name, NULL, NULL);
    init->arguments = read_slot(source);
    Statement *own = statement(OWN, cursor, init);
    own->class_name = own->constructor = contract->iterator_name;
    if (!paired) own->snapshot_source = source_name;
    guard->body = own;

    /* A call may destroy the source. Check on each side of advancement
       and again after materializing the item, before publishing it. */
    Expression *advance = expr(METHOD, at(site, "moveNext"), read_slot(cursor), NULL);
    Expression *test = expr(BINARY, at(site, "&&"), source_test(source, "!="), advance);
    test = expr(BINARY, at(site, "&&"), test, source_test(source, "!="));
    Statement *step = statement(WHILE, site, test);
    step->loop_label = loop->loop_label;
    own->next = step;
    Class *cursor_type = require_class(contract->iterator_name);
    if (!paired) advance->iterator_cursor = cursor_type;
    Statement **tail = &step->body;
    Token selection = {0};
    if (paired) {
        /* Pin the selected position only after advancement. The weak guard
           unwinds with both bindings before the next moveNext(). */
        char *name = allocate(32);
        snprintf(name, 32, "w_<selection%u>", id);
        selection = at(site, name);
        Statement *watch = statement(OBSERVE, selection, read_slot(cursor));
        watch->class_name = contract->iterator_name;
        watch->iterator_source = ITERATION_PAIRED;
        *tail = watch;
        tail = &watch->next;
    }
    for (unsigned i = 0; i < (paired ? 2u : 1u); ++i) {
        Token binding = i ? loop->iteration_value : site;
        Type type = i ? loop->iteration_type : loop->type;
        Expression *call = expr(METHOD, at(site, i ? "currentValue" : "current"), read_slot(cursor), NULL);
        if (!paired) call->iterator_cursor = cursor_type;
        Statement *item = statement(type ? DECLARE : OBSERVE, binding, call);
        item->type = type;
        item->class_name = i ? loop->iteration_class : loop->class_name;
        *tail = item;
        Expression *invalid = source_test(source, "==");
        if (paired)
            invalid = expr(BINARY, at(site, "||"), invalid, source_test(selection, "=="));
        Statement *expired = statement(IF, site, invalid);
        expired->body = statement(BREAK, at(site, "break"), NULL);
        item->next = expired;
        tail = &expired->next;
    }
    *tail = loop->body;
    *loop = (Statement){.kind = BLOCK, .token = site, .body = observe, .next = loop->next,
                        .range = loop->range};
}

static CollectionMember iteration_declaration(Statement *s, unsigned index) {
    Type type = index ? s->iteration_type : s->type;
    int child = index ? s->iteration_collection : s->list_type;
    Token name = index ? s->iteration_class : s->class_name;
    return (CollectionMember){type ? type : WEAK, child, type ? NULL : reference_class(name, child)};
}

static int item_copy_can_fail(Type type) {
    if (!type || type == WEAK || type == EMBEDDED) return 1;
    Type base = base_value_type(type);
    StructType *structure = struct_for_type(base);
    return base == TEXT || (structure && structure->managed);
}

static CollectionMember declared_source(Expression *e);

static Class *declared_class(Class *known, Token name) {
    if (known) return known;
    return name.text && !name.generic_type ? find_class(name) : NULL;
}

/* Read signatures without invoking inference or binding the expression.
   Only project an unambiguous weak result. The call itself can still throw. */
static Class *declared_call(Expression *e) {
    GenericSignature *sig = NULL;
    Function *fn = e->specialization;
    if (!fn && e->kind == METHOD) {
        CollectionMember receiver = declared_source(e->left);
        if (receiver.child) return NULL;
        Class *owner = receiver.referent;
        if (!owner && e->left->kind == VARIABLE && !find_local(e->left->token.text))
            owner = declared_class(NULL, e->left->token);
        if (!owner) return NULL;
        fn = method_at_arity(owner, e->token.text, call_arity(e->arguments));
        if (fn && fn->generic_template) sig = generic_method_signature(fn);
    } else if (!fn) {
        if (!e->left || e->left->kind != VARIABLE) return NULL;
        Binding *local = find_local(e->left->token.text);
        if (local) {
            StructType *alias = struct_for_type(local->type);
            return alias && alias->callable_type && alias->callable_result == WEAK
                   ? alias->callable_result_class : NULL;
        }
        /* Lookup may record an explicit specialization on the call. */
        Expression probe = *e;
        fn = find_function_call(&probe);
        if (!fn) sig = generic_signature(e->token);
    }
    if (sig) fn = &sig->function;
    if (!fn || fn->type != WEAK || (fn->generic_template && !sig)) return NULL;
    if (!sig || !sig->result_parameter)
        return declared_class(fn->result_class, fn->result_class_name);
    return declared_generic_result(e, sig, declared_source);
}

/* Outer loops need step effects before discovery binds the nested loop.
   Follow declared storage only. Never evaluate the source, infer a generic
   call or cache a flow-dependent binding during convergence. */
static CollectionMember declared_source(Expression *e) {
    Binding *binding = NULL;
    if (e->kind == CALL || e->kind == METHOD)
        return (CollectionMember){WEAK, 0, declared_call(e)};
    if (e->kind == VARIABLE) {
        binding = find_local(e->token.text);
    } else if (e->kind == FIELD || e->kind == INDEX) {
        CollectionMember owner = declared_source(e->left);
        if (e->kind == INDEX) {
            CollectionShape shape = collection_shape(owner.child, owner.referent);
            if (shape.count) return shape.members[shape.count - 1];
        } else if (!owner.child && owner.referent) {
            binding = find_field(owner.referent, e->token.text);
        }
    }
    return binding ? (CollectionMember){binding->type, binding->list_type, binding->class_type}
                   : (CollectionMember){0};
}

IterationEffect iteration_effect(Statement *loop) {
    const Iteration *plan = loop->iteration;
    CollectionShape shape = {0};
    unsigned count = loop->iteration_value.text ? 2u : 1u;
    if (plan) {
        if (plan->enumeration) return ITER_ENUM;
    } else {
        Expression *source = loop->value;
        if (source->kind == VARIABLE && !find_local(source->token.text)) {
            StructType *type = find_struct(source->token);
            return type && type->enum_type ? ITER_ENUM : ITER_CALL;
        }
        CollectionMember item = declared_source(source);
        shape = collection_shape(item.child, item.referent);
        if (!shape.count && item.referent && !item.child) {
            Class *contract = collection_contract(item.referent, 0);
            if (contract && !contract->iterator_name.generic_type) {
                Class *cursor = find_class(contract->iterator_name);
                if (count == 1 && cursor && cursor_allocation_only(cursor)) return ITER_CURSOR;
            }
        }
        if (shape.count < count) return ITER_CALL;
    }
    const CollectionMember *items = plan ? plan->items : shape.members;
    for (unsigned i = 0; i < count; ++i)
        if (item_copy_can_fail(items[i].type)) return ITER_COPY;
    return ITER_PLAIN;
}

void resolve_iteration(Statement *s, unsigned *next_id) {
    Expression *source = s->value;
    locate(source->token);
    Iteration plan = {.count = s->iteration_value.text ? 2u : 1u};
    StructType *type = source->kind == VARIABLE && !find_local(source->token.text)
                     ? find_struct(source->token) : NULL;
    if (type && type->enum_type) {
        if (plan.count != 1 || s->type != type->type)
            fail("enum iteration requires one value binding of the same enum type");
        require_visible(source->token, type->exported);
        plan.enumeration = type;
        plan.items[0].type = type->type;
    } else {
        Binding *binding = object_binding(source);
        int tag = binding->list_type;
        Class *contract;
        CollectionShape shape = iteration_shape(tag, binding->runtime_type, binding->class_type, &contract);
        if (!shape.count) {
            if (!tag) fail("for-in requires a list, map, set or enum type, or an explicit iterates clause");
            fail("for-in requires a list, map, set or enum type");
        }
        if (plan.count > shape.count) fail("key/value for-in requires a map or paired cursor");
        plan.collection = tag;
        plan.map = map_or_set_tag(tag) ? map_type(tag) : NULL;
        for (unsigned i = 0; i < plan.count; ++i) {
            locate(i ? s->iteration_value : s->token);
            CollectionMember declared = iteration_declaration(s, i);
            CollectionMember item = shape.members[i];
            if (declared.type != iteration_slot(item) || declared.child != item.child ||
                declared.referent != item.referent)
                fail("%s", contract ? (i ? "for-in binding must match iterator currentValue() result" :
                                             "for-in binding must match iterator current() result") :
                     i ? "for-in value binding must match the map value type" :
                     !plan.map ? "for-in binding must match the list element type" :
                     shape.count == 1 ? "for-in binding must match the set element type" :
                     "for-in binding must match the map key type");
            plan.items[i] = item;
        }
        if (contract) {
            expand_iteration(s, contract, ++*next_id);
            return;
        }
    }
    Iteration *resolved = allocate(sizeof(*resolved));
    *resolved = plan;
    s->iteration = resolved;
}

void bind_iteration(Statement *s) {
    /* Flow analysis may visit a nested loop before discovery reaches it.
       Use the written types during speculative passes, never cache them. */
    const Iteration *plan = s->iteration;
    unsigned count = plan ? plan->count : (s->iteration_value.text ? 2u : 1u);
    for (unsigned i = 0; i < count; ++i) {
        CollectionMember item = plan ? plan->items[i] : iteration_declaration(s, i);
        bind_token(i ? &s->iteration_value : &s->token, iteration_slot(item));
        meo_context->locals->class_type = item.referent;
        meo_context->locals->list_type = item.child;
    }
}
