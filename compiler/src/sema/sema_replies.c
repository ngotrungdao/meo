#include "sema_discovery.h"

/* The provider receives a ticket. The referenced handler and any
   explicitly owned closure environment stay in the invoking scope. */
static int reply_value(Type type, int extended) {
    if (is_primitive_scalar(type)) return 1;
    StructType *record = struct_for_type(type);
    return extended && (type == TEXT || (record && record->reply_checked));
}

static int reply_local_value(Type type, int extended) {
    StructType *record = struct_for_type(type);
    return reply_value(type, extended) || (extended && record && record->reply_text_fields);
}

/* Provider declarations check key eligibility here. Handler parameters
   already have validated map types and only need the scalar shape. */
int reply_map_shape(MapType *map, int provider) {
    return is_primitive_scalar(map->key) && (!provider || map_key_supported(map->key)) &&
           (map->value == VOID || is_primitive_scalar(map->value));
}

int reply_row_shape(int tag) {
    int child = nested_list_child(tag);
    return !weak_list(tag) && value_list(child) && is_primitive_scalar(list_element_type(child));
}

static int reply_function(Function *fn, int extended) {
    if (!fn || !reply_value(fn->type, extended) || fn->owner || fn->struct_owner || fn->external ||
        fn->generic_template || fn->generic_instance || fn->closure_invoke ||
        fn->task_body || fn->isolate_body || fn->captures || !fn->body)
        return 0;
    for (Binding *p = fn->parameters; p; p = p->next) {
        if (reply_value(p->type, extended)) continue;
        if (extended && p->runtime_type == RT_NATIVE_VIEW && p->buffer_mode == BUFFER_READ) continue;
        if (!extended || p->type != WEAK || p->runtime_type) return 0;
        if (!p->list_type && (!p->class_type || p->class_type->interface_type)) return 0;
        MapType *map = map_type(p->list_type);
        if (map) {
            if (!reply_map_shape(map, 0)) return 0;
        } else if (nested_list(p->list_type)) {
            if (!reply_row_shape(p->list_type)) return 0;
        } else if (p->list_type == LIST_WEAK && p->class_type) continue;
        else if (p->list_type && (!value_list(p->list_type) ||
                   !reply_local_value(list_element_type(p->list_type), extended))) return 0;
    }
    return 1;
}

void discover_reply(Expression *args, Function *target) {
    unsigned last = parameter_count(target) - 1;
    CallArgument *bound = bind_native_arguments(args, target, last + 1);
    Binding *reply = bound[last].parameter;
    for (unsigned i = 0; i < last; ++i) {
        Binding *p = bound[i].parameter;
        Expression *input = bound[i].input;
        if (p->type == WEAK) {
            locate(input->token);
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!local || (local->type != OBJECT && local->type != WEAK) ||
                local->class_type != p->class_type || local->list_type != p->list_type || equal(input->token.text, "this"))
                fail("c_reply weak ID requires a matching pre-existing class local");
            if (local->local_owner) local->local_owner->owner_exposed = 1;
        }
        discover_value(input, p->type, p->class_type);
    }
    Expression *arg = bound[last].input;
    locate(arg->token);
    unsigned arity = 0;
    for (Binding *slot = reply->reply_inputs; slot; slot = slot->next) ++arity;
    int sink = reply->reply_result && reply->reply_result->list_type;
    if (sink) ++arity;
    Function *fn = NULL;
    Binding *local = arg->kind == VARIABLE && !arg->type_arguments && !arg->token.qualified ?
                     find_local(arg->token.text) : NULL;
    if (arity && local && local->closure_owner && local->local_owner) {
        Expression *init = local->local_owner->value;
        if (init && init->kind == LAMBDA) {
            fn = init->lambda;
            if (fn->task_body || fn->isolate_body || !fn->closure_signature || !fn->body)
                fail("c_reply requires a synchronous owned closure");
            for (Binding *c = fn->captures; c; c = c->next) {
                if (reply_value(c->type, 1)) continue;
                if (c->type != WEAK || c->list_type || c->runtime_type ||
                    !c->class_type || c->class_type->interface_type)
                    fail("c_reply captures require checked value copies or weak class observations");
            }
        }
    }
    if (arg->kind == VARIABLE && !arg->type_arguments && !arg->token.generic_type &&
        !find_local(arg->token.text))
        fn = find_function_with_arity(arg->token, arity ? arity : 1);
    if (!arity) {
        if (!reply_function(fn, 0) || parameter_count(fn) != 1 || fn->parameters->named_parameter ||
            fn->parameters->type != reply->reply_input || fn->type != reply->reply_output)
            fail("c_reply requires a named top-level %s(%s) Meo function",
                 type_name(reply->reply_output), type_name(reply->reply_input));
    } else {
        if ((!fn || (!fn->closure_signature && !reply_function(fn, 1))) || parameter_count(fn) != arity ||
            fn->type != (sink ? BOOL : reply->reply_output))
            fail("c_reply requires a named top-level handler with %u positional inputs and exact result", arity);
        Binding *p = fn->parameters;
        unsigned index = 0;
        for (Binding *slot = reply->reply_inputs; slot; slot = slot->next, p = p->next) {
            ++index;
            if (p->named_parameter || p->type != slot->type || p->runtime_type != slot->runtime_type || p->list_type != slot->list_type ||
                p->class_type != slot->class_type)
                fail("c_reply handler input %u must match the declared positional type", index);
        }
        if (sink && (p->type != WEAK || p->named_parameter || p->list_type != reply->reply_result->list_type ||
                     p->class_type != reply->reply_result->class_type))
            fail("c_reply requires a final matching weak output collection");
        if (fn->reply_roots && fn->reply_sink != p)
            fail("c_reply cannot mix handler input and output roles");
        fn->reply_sink = p;
    }
    if (!fn->reply_roots) {
        fn->next_reply_handler = meo_context->reply_handlers;
        meo_context->reply_handlers = fn;
    }
    fn->reply_roots |= arity ? 2 : 1;
    if (local) {
        semantic_observe(MEO_SEMANTIC_LOCAL_REFERENCE, &arg->token, local->type, local->id, NULL);
    } else {
        require_visible(arg->token, fn->exported);
        semantic_observe(MEO_SEMANTIC_FUNCTION_REFERENCE, &arg->token, fn->type, fn, NULL);
    }
    arg->callable_target = fn;
    fn->reply_state = REPLY_ROOT;
}

/* Use the resolved targets, never a second lookup by spelling. The work
   stack lives in the compilation arena so long call chains do not recurse
   through the compiler's C stack. Each reachable body is checked once. */
typedef struct ReplyCheck {
    Function *fn;
    Token site;
    int finish;
    struct ReplyCheck *next;
} ReplyCheck;

static void queue_reply(ReplyCheck **work, Function *fn, Token site) {
    ReplyCheck *item = allocate(sizeof(*item));
    *item = (ReplyCheck){fn, site, 0, *work};
    *work = item;
}

static Binding *reply_parameter_read(Function *fn, Expression *e) {
    if (!e || e->kind != VARIABLE || e->static_access || e->token.qualified) return NULL;
    for (Binding *p = fn->parameters; p; p = p->next)
        if (equal(p->name, e->token.text)) return p;
    for (Binding *c = fn->captures; c; c = c->next)
        if (equal(c->name, e->token.text)) return c;
    return NULL;
}

/* Only scalar fields of observed classes may participate in a reply.
   Direct weak reads and method reads must see the same staged value. */
static int reply_readable_field(Function *fn, Expression *e) {
    if (e->static_access || e->callable_target || e->token.qualified) return 0;
    if (fn->owner && e->left && e->left->kind == VARIABLE && equal(e->left->token.text, "this")) {
        for (Class *c = fn->owner; c; c = c->base)
            for (Binding *field = c->fields; field; field = field->next)
                if (equal(field->name, e->token.text)) {
                    if (!is_primitive_scalar(field->type)) return 0;
                    e->reply_field = 1;
                    return 1;
                }
        return 0;
    }
    if (!e->weak_access) {
        Expression *base = e->left;
        while (base && (base->kind == FIELD || base->kind == INDEX)) {
            if (base->weak_access) return 0;
            base = base->left;
        }
        Binding *p = reply_parameter_read(fn, base);
        return base && base->kind == VARIABLE && (!p || p->type != WEAK);
    }
    int indexed = e->left && e->left->kind == INDEX;
    Binding *p = reply_parameter_read(fn, indexed ? e->left->left : e->left);
    if (!p || p->type != WEAK || !p->class_type ||
        (indexed ? p->list_type != LIST_WEAK : p->list_type != 0)) return 0;
    for (Class *c = p->class_type; c; c = c->base)
        for (Binding *f = c->fields; f; f = f->next)
            if (equal(f->name, e->token.text) && is_primitive_scalar(f->type)) {
                e->reply_field = 1;
                return 1;
            }
    return 0;
}

static void reply_expression(Expression *e, ReplyCheck **work, Function *fn, int extended) {
    if (!e) return;
    locate(e->token);
    switch (e->kind) {
    case VARIABLE:
        /* A borrowed view is consumed only by the two direct receiver
           cases below. Never treat its descriptor as an ordinary value. */
        if (extended) {
            Binding *p = reply_parameter_read(fn, e);
            if (p && p->runtime_type == RT_NATIVE_VIEW)
                fail("c_reply borrowed bytes allow only count and indexed reads");
        }
        /* No free variables or implicit receiver. */
        if (!e->static_access && !e->callable_target && !e->token.qualified) return;
        break;
    case LITERAL:
        if ((extended && e->token.kind == STRING) || e->token.kind == NUMBER || e->token.kind == CHARACTER ||
            (e->token.kind == NAME && (equal(e->token.text, "true") ||
                                       equal(e->token.text, "false")))) return;
        break;
    case BINARY:
        if (e->text_concatenation)
            fail("c_reply permits string copies and comparisons only");
        if (e->coalesce_throw_line || (!extended && equal(e->token.text, "??"))) break;
        reply_expression(e->left, work, fn, extended);
        reply_expression(e->right, work, fn, extended);
        return;
    case LOGICAL_NOT: case NEGATE:
        reply_expression(e->left, work, fn, extended);
        return;
    case FIELD:
        if (!extended || !reply_readable_field(fn, e)) break;
        reply_expression(e->left, work, fn, extended);
        return;
    case INDEX: {
        Binding *p = reply_parameter_read(fn, e->left);
        if (extended && p && p->runtime_type == RT_NATIVE_VIEW) {
            reply_expression(e->right, work, fn, extended);
            return;
        }
        if (extended && e->left->kind == INDEX) {
            p = reply_parameter_read(fn, e->left->left);
            if (!p || !nested_list(p->list_type)) break;
        }
        if (!extended || (e->left->kind != FIELD && (!p || !p->list_type))) break;
        reply_expression(e->left, work, fn, extended);
        reply_expression(e->right, work, fn, extended);
        return;
    }
    case METHOD: {
        Binding *p = reply_parameter_read(fn, e->left);
        if (extended && p && p->runtime_type == RT_NATIVE_VIEW && equal(e->token.text, "count") && !e->arguments)
            return;
        Function *method = e->direct_call;
        if (extended && p && p == fn->reply_sink && !method && e->weak_access &&
            (equal(e->token.text, "add") || equal(e->token.text, "insert"))) {
            for (Expression *arg = e->arguments; arg; arg = arg->next)
                reply_expression(arg, work, fn, extended);
            return;
        }
        if (extended && method && p && p->class_type && !p->list_type &&
            p->type == WEAK && e->weak_access && method->owner == p->class_type &&
            !method->static_method && !method->virtual_root && !method->declares_virtual &&
            !method->declares_override && !method->abstract_method && !method->generic_instance &&
            !method->generic_template && !method->external && method->body &&
            (is_primitive_scalar(method->type) || method->type == VOID)) {
            for (Binding *a = method->parameters; a; a = a->next)
                if (!is_primitive_scalar(a->type) || a->named_parameter)
                    fail("c_reply method requires positional scalar arguments");
            queue_reply(work, method, e->token);
            for (Expression *arg = e->arguments; arg; arg = arg->next)
                reply_expression(arg, work, fn, extended);
            return;
        }
        if (!extended || !p || !p->list_type || e->direct_call ||
            !(equal(e->token.text, "count") || equal(e->token.text, "contains") ||
              equal(e->token.text, "containsKey"))) break;
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            reply_expression(arg, work, fn, extended);
        return;
    }
    case CALL:
        if (!e->left || e->left->kind != VARIABLE) break;
        if (extended && !e->direct_call) {
            StructType *s = find_struct(e->token);
            if (!s || (!s->reply_checked && !s->reply_text_fields)) break;
            for (Expression *arg = e->arguments; arg; arg = arg->next)
                reply_expression(arg, work, fn, extended);
            return;
        }
        if (!reply_function(e->direct_call, extended) || e->direct_call->reply_sink) break;
        if (e->direct_call->reply_loop) fail("c_reply helper cannot iterate");
        e->direct_call->reply_helper = 1;
        for (Binding *arg = e->direct_call->parameters; arg; arg = arg->next)
            if (arg->runtime_type == RT_NATIVE_VIEW) fail("c_reply cannot forward a borrowed view");
        queue_reply(work, e->direct_call, e->token);
        for (Expression *arg = e->arguments; arg; arg = arg->next)
            reply_expression(arg, work, fn, extended);
        return;
    default: break;
    }
    if (extended)
        fail("c_reply requires checked values, read-only observations and verified direct helpers");
    fail("c_reply allows only scalar expressions and direct scalar helpers");
}

static void reply_statements(Statement *body, ReplyCheck **work, Function *fn, int extended, int loop) {
    for (Statement *s = body; s; s = s->next) {
        locate(s->token);
        switch (s->kind) {
        case RETURN: case IF: break;
        case FOR_IN: {
            Binding *source = reply_parameter_read(fn, s->value);
            for (Binding *capture = fn->captures; capture; capture = capture->next)
                if (source == capture) fail("c_reply cannot iterate a capture");
            if (!extended || loop || !(fn->reply_roots & 2) || fn->reply_helper ||
                !source || source == fn->reply_sink || source->type != WEAK ||
                !value_list(source->list_type) || !is_primitive_scalar(list_element_type(source->list_type)))
                fail("c_reply iteration requires a top-level scalar list input");
            fn->reply_loop = 1;
            break;
        }
        case BREAK: case CONTINUE:
            if (!loop) fail("c_reply requires an enclosing snapshot loop");
            break;
        case INVOKE:
            if (!extended || !s->value || s->value->kind != METHOD ||
                (!s->value->direct_call && (!fn->reply_sink ||
                 reply_parameter_read(fn, s->value->left) != fn->reply_sink)))
                fail("c_reply forbids waits, loops and unverified statements");
            break;
        case BLOCK:
            if (s->atomic_block || s->unsafe_block)
                fail("c_reply forbids unsafe and atomic blocks");
            break;
        case DECLARE:
            if (!reply_local_value(s->type, extended))
                fail(extended ? "c_reply requires an approved value local" :
                                "c_reply requires non-null scalar locals");
            break;
        case ASSIGN: {
            Expression *place = s->destination;
            if (extended && fn->owner && place && place->kind == FIELD && place->left &&
                place->left->kind == VARIABLE && equal(place->left->token.text, "this") &&
                !s->assign_if_absent && reply_readable_field(fn, place)) {
                place->reply_field = 2;
                break;
            }
            if (extended) {
                while (place && (place->kind == FIELD || place->kind == INDEX)) {
                    if (place->weak_access || (place->kind == INDEX && place->left->kind != FIELD))
                        fail("c_reply requires read-only weak access");
                    place = place->left;
                }
            }
            Binding *p = reply_parameter_read(fn, place);
            for (Binding *c = fn->captures; c; c = c->next)
                if (p == c) fail("c_reply requires read-only captures");
            if (!place || place->kind != VARIABLE || (p && p->type == WEAK) || s->assign_if_absent)
                fail("c_reply requires local assignment");
            reply_expression(s->destination, work, fn, extended);
            break;
        }
        case THROW: {
            Expression *e = s->value;
            StructType *ex = e && e->kind == CALL && !e->arguments ? find_struct(e->token) : NULL;
            if (!ex || !ex->exception_type || ex->fields || ex->generic_instance)
                fail("c_reply can throw only an empty exception");
            continue;
        }
        default:
            fail("c_reply forbids waits, loops and unverified statements");
        }
        reply_expression(s->value, work, fn, extended);
        reply_statements(s->body, work, fn, extended, loop || s->kind == FOR_IN);
        reply_statements(s->alternative, work, fn, extended, loop);
    }
}

static void verify_reply_mode(unsigned mode) {
    for (Function *fn = meo_context->reply_handlers; fn; fn = fn->next_reply_handler) {
        if (!(fn->reply_roots & mode)) continue;
        ReplyCheck *work = NULL;
        queue_reply(&work, fn, fn->name);
        while (work) {
            ReplyCheck *item = work;
            work = item->next;
            Function *target = item->fn;
            if (item->finish) {
                target->reply_verified |= mode;
                target->reply_state = REPLY_VERIFIED;
                continue;
            }
            if (target->reply_verified & mode) continue;
            if (target->reply_state == REPLY_VISITING) {
                locate(item->site);
                fail("c_reply forbids recursive helper calls");
            }
            target->reply_state = REPLY_VISITING;
            item->finish = 1;
            work = item;
            reply_statements(target->body, &work, target, mode == 2, 0);
        }
    }
}

void verify_replies(void) {
    verify_reply_mode(1);
    verify_reply_mode(2);
}
