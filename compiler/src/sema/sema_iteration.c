#include "sema_internal.h"
#include "flow.h"

static Function *operation(Class *cursor, const char *name) {
    Function *method = find_method(cursor, name);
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
    Binding *arg = cursor->constructor ? cursor->constructor->parameters : NULL;
    if (!arg || arg->next || arg->type != WEAK || arg->list_type || arg->class_type != source ||
        arg->named_parameter || resource_borrowed(arg))
        fail("iterator '%s' requires one weak constructor parameter of type '%s'",
             cursor->name.text, source->name.text);
    if (operation(cursor, "moveNext")->type != BOOL)
        fail("iterator moveNext() must return bool");
    Function *current = operation(cursor, "current");
    if (!readable_result(current))
        fail("iterator current() must return a value or weak object");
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
    Function *get = find_method(source, "get");
    Function *set = find_method(source, "set");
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
    if (receiver->list_type) return NULL;
    locate(e->token);
    Class *contract = collection_contract(receiver->class_type, 1);
    if (!contract) fail("user-defined indexing requires an explicit indexed clause");
    if (write && !find_method(contract, "set"))
        fail("indexed source is read-only");
    Expression call = *e;
    call.kind = METHOD;
    call.token.text = write ? "set" : "get";
    return resolve_method(&call, receiver);
}

static Type iteration_slot(CollectionMember item) {
    return item.type == EMBEDDED ? WEAK : item.type;
}

/* Discovery and generic constraints share source selection. Keep the
   stored member kind until binding so lowering can distinguish owners. */
static CollectionShape iteration_shape(int tag, Class *source, Class **contract) {
    *contract = NULL;
    if (tag) return collection_shape(tag, source);
    *contract = collection_contract(source, 0);
    if (!*contract) return (CollectionShape){0};
    Function *current = operation(require_class((*contract)->iterator_name), "current");
    return (CollectionShape){"Iterator", 1, {{current->type, 0, weak_result_class(current)}}};
}

CollectionMember iterable_item(int tag, Class *source) {
    Class *contract;
    CollectionShape shape = iteration_shape(tag, source, &contract);
    if (!shape.count)
        fail("%s", tag ? "expected an iterable collection" : "source does not satisfy iterable constraint");
    CollectionMember item = shape.members[0];
    if (item.child) fail("nested collections cannot be generic iteration elements");
    item.type = iteration_slot(item);
    return item;
}

static Token at(Token location, const char *text) {
    return (Token){NAME, text, location.line, location.path, location.unit};
}

static Expression *expr(ExpressionKind kind, Token token, Expression *left, Expression *right) {
    Expression *e = allocate(sizeof(*e));
    *e = (Expression){.kind = kind, .token = token, .left = left, .right = right};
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
    *s = (Statement){.kind = kind, .token = token, .value = value};
    return s;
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
    observe->iterator_source = 1;
    Statement *guard = statement(IF, site, source_test(source, "!="));
    observe->next = guard;
    Expression *init = expr(NEW_OBJECT, contract->iterator_name, NULL, NULL);
    init->arguments = read_slot(source);
    Statement *own = statement(OWN, cursor, init);
    own->class_name = own->constructor = contract->iterator_name;
    guard->body = own;

    /* A call may destroy the source. Check on each side of advancement
       and again after materializing the item, before publishing it. */
    Expression *advance = expr(METHOD, at(site, "moveNext"), read_slot(cursor), NULL);
    Expression *test = expr(BINARY, at(site, "&&"), source_test(source, "!="), advance);
    test = expr(BINARY, at(site, "&&"), test, source_test(source, "!="));
    Statement *step = statement(WHILE, site, test);
    own->next = step;
    Expression *current = expr(METHOD, at(site, "current"), read_slot(cursor), NULL);
    Statement *item = statement(loop->type ? DECLARE : OBSERVE, site, current);
    item->type = loop->type;
    item->class_name = loop->class_name;
    step->body = item;
    Statement *expired = statement(IF, site, source_test(source, "=="));
    expired->body = statement(BREAK, at(site, "break"), NULL);
    item->next = expired;
    expired->next = loop->body;
    *loop = (Statement){.kind = BLOCK, .token = site, .body = observe, .next = loop->next};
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

IterationEffect iteration_effect(Statement *loop) {
    const Iteration *plan = loop->iteration;
    if (plan) {
        if (plan->enumeration) return ITER_ENUM;
        for (unsigned i = 0; i < plan->count; ++i)
            if (item_copy_can_fail(plan->items[i].type)) return ITER_COPY;
    } else {
        /* An enclosing try or loop can be planned before discovery reaches
           this source. Never specialize or cache a speculative binding. */
        Expression *source = loop->value;
        if (source->kind != VARIABLE) return ITER_CALL;
        Binding *local = find_local(source->token.text);
        if (!local) {
            StructType *type = find_struct(source->token);
            return type && type->enum_type ? ITER_ENUM : ITER_CALL;
        }
        if (!local->list_type) return ITER_CALL;
        if (item_copy_can_fail(loop->type) ||
            (loop->iteration_value.text && item_copy_can_fail(loop->iteration_type)))
            return ITER_COPY;
    }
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
        CollectionShape shape = iteration_shape(tag, binding->class_type, &contract);
        if (!shape.count) {
            if (!tag) fail("for-in requires a list, map, set or enum type, or an explicit iterates clause");
            if (tag == LIST_NATIVE_VIEW) fail("NativeView iteration is not supported");
            if (tag == LIST_UTF8_DECODER) fail("Utf8Decoder iteration is not supported");
            if (tag == LIST_CHILD_PROCESS) fail("ChildProcess iteration is not supported");
            if (tag == LIST_NATIVE_RESOURCE) fail("NativeResource iteration is not supported");
            if (tag == LIST_NATIVE_BUFFER) fail("NativeBuffer iteration is not supported");
            if (tag == LIST_NATIVE_CALLBACK) fail("NativeCallback iteration is not supported");
            if (tcp_type(tag))
                fail("%s iteration is not supported", tag == LIST_TCP_LISTENER ? "TcpListener" : "TcpStream");
            fail("for-in requires a list, map, set or enum type");
        }
        if (plan.count > shape.count) fail("key/value for-in requires a map");
        plan.collection = tag;
        plan.map = tag < 0 ? map_type(tag) : NULL;
        for (unsigned i = 0; i < plan.count; ++i) {
            locate(i ? s->iteration_value : s->token);
            CollectionMember declared = iteration_declaration(s, i);
            CollectionMember item = shape.members[i];
            if (declared.type != iteration_slot(item) || declared.child != item.child ||
                declared.referent != item.referent)
                fail("%s", contract ? "for-in binding must match iterator current() result" :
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
        locals->class_type = item.referent;
        locals->list_type = item.child;
    }
}
