#include "sema_internal.h"
#include <errno.h>
#include <math.h>
#include <float.h>
#include <stdlib.h>

typedef struct GenericImplementation {
    Function *method;
    Class *class_type;
    struct GenericImplementation *next;
} GenericImplementation;

Function *generic_implementation(Function *root, Class *class_type) {
    for (GenericImplementation *entry = root->implementations; entry; entry = entry->next)
        if (entry->class_type == class_type)
            return entry->method;
    return NULL;
}

Function *resolved_specialization(Expression *call, Function *method) {
    if (!call->specialization || call->specialization->generic_origin != method)
        fatal_error("internal error: unresolved generic method '%s'", call->token.text);
    return call->specialization;
}

void validate_specializations(void) {
    specialize_functions();
    validate_pending_layouts();
    validate_specialization_types();
    validate_late_generic_classes();
}

static int prepare_dispatches(void) {
    int added = 0;
    for (Function *root = meo_context->functions; root; root = root->next) {
        if (!root->generic_origin || root->virtual_root != root)
            continue;
        for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
            if (class_type->interface_type || class_type->abstract_class ||
                !reference_assignable(class_type, root->owner) ||
                generic_implementation(root, class_type))
                continue;
            Function *template = method_at_arity(class_type, root->name.text, parameter_count(root));
            if (!template || !template->generic_template) {
                locate(root->name);
                fail("missing generic implementation of method '%s'", root->name.text);
            }
            Expression call = {0};
            call.token = root->name;
            Specialization *previous = set_specialization_context(root->generic_instance);
            Function *method = template == root->generic_origin ? root :
                specialize_method_call(&call, template, root->generic_instance->arguments);
            set_specialization_context(previous);
            validate_specializations();
            if (!same_function_signature(root, method)) {
                locate(root->name);
                fail("specialization of '%s' must match its dispatch signature", root->name.text);
            }
            GenericImplementation *entry = allocate(sizeof(*entry));
            *entry = (GenericImplementation){method, class_type, root->implementations};
            root->implementations = entry;
            added = 1;
        }
    }
    return added;
}

/* Visit bodies containing generic operations, closures or iteration. This
   keeps unrelated native operations and ownership checks on their normal path. */
static int needs_block(Statement *body);

static int scan_expression(Expression *e, int *live) {
    if (!e)
        return 0;
    if (live && flow_receiver_boundary(e)) *live = 0;
    /* Schedule a typed visit only. Uninstantiated generic bodies have no AST. */
    if (e->kind == METHOD && native_conversion_name(e->token.text)) return 1;
    if (e->kind == INDEX || (e->kind == VARIABLE && (e->type_arguments || generic_signature(e->token))) ||
        (e->kind == LAMBDA && !e->lambda->task_body) ||
        (e->kind == CALL && (e->specialization || (e->left && e->left->specialization) ||
                             generic_signature(e->token) || generic_alias_export(e->token) >= 0)) ||
        (e->kind == NEW_OBJECT && !e->list_type && !e->runtime_type && !e->token.generic_type &&
         generic_class_export(e->token) >= 0) ||
        ((e->kind == METHOD || e->kind == FIELD) && generic_method_named(e->token.text)))
        return 1;
    if (scan_expression(e->left, live) || scan_expression(e->right, live))
        return 1;
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (scan_expression(arg, live))
            return 1;
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
        if (scan_expression(arm->result, live) || scan_expression(arm->pattern->constant, live))
            return 1;
    return e->lambda && needs_block(e->lambda->body);
}

static int needs_expression(Expression *e) {
    return scan_expression(e, NULL);
}

/* Commit effects only when skipping discovery. Otherwise visit in
   evaluation order, after arguments. Lambda bodies have their own scope. */
static int needs_visit(Expression *e) {
    if (meo_context->report || meo_context->effect_discovery) return e != NULL;
    int live = meo_context->current_this_live;
    if (scan_expression(e, &live)) return 1;
    meo_context->current_this_live = live;
    return 0;
}

/* A loop can weaken an argument type on the next pass. Inference records
   its choices on call nodes, so probe a private expression tree until
   discovery reaches the stable input. All copies use the compiler arena. */
static Expression *probe_copy(Expression *e) {
    if (!e) return NULL;
    Expression *copy = allocate(sizeof(*copy));
    *copy = *e;
    copy->left = probe_copy(e->left);
    copy->right = probe_copy(e->right);
    Expression **tail = &copy->arguments;
    for (Expression *arg = e->arguments; arg; arg = arg->next) {
        *tail = probe_copy(arg);
        tail = &(*tail)->next;
    }
    SwitchArm **arm = &copy->switch_arms;
    for (SwitchArm *item = e->switch_arms; item; item = item->next) {
        *arm = allocate(sizeof(**arm));
        **arm = *item;
        (*arm)->result = probe_copy(item->result);
        arm = &(*arm)->next;
    }
    /* Lambda inference inspects a single return expression only. */
    Statement *body = e->lambda ? e->lambda->body : NULL;
    if (body && body->kind == RETURN && !body->next) {
        copy->lambda = allocate(sizeof(*copy->lambda));
        *copy->lambda = *e->lambda;
        copy->lambda->body = allocate(sizeof(*body));
        *copy->lambda->body = *body;
        copy->lambda->body->value = probe_copy(body->value);
    }
    return copy;
}

Type flow_expression_type(Expression *subject) {
    return expression_value_type(needs_expression(subject) ? probe_copy(subject) : subject);
}

static int needs_block(Statement *body) {
    for (Statement *s = body; s; s = s->next) {
        if (s->copy_constructor || s->kind == FOR_IN || needs_expression(s->value) || needs_expression(s->destination) ||
            needs_block(s->body) || needs_block(s->alternative) || needs_block(s->finally_body))
            return 1;
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            if (needs_block(arm->body) || needs_expression(arm->pattern->constant))
                return 1;
        for (CatchClause *c = s->catches; c; c = c->next)
            if (needs_block(c->body))
                return 1;
    }
    return 0;
}

static FlowRoutes discover_block(Statement *body, Type result, Class *result_class);
static void discover(Expression *e, Type expected, Class *weak);

/* Check the signed expression as one literal so the minimum signed
   value remains representable. Use the destination precision. */
void check_number(Expression *e, Type type) {
    int negative = e->kind == NEGATE && equal(e->token.text, "-");
    Expression *number = negative ? e->left : e;
    if (!number || number->kind != LITERAL || number->token.kind != NUMBER) return;
    const char *text = number->token.text;
    locate(e->token);
    errno = 0;
    if (is_float_type(type)) {
        double n = type == FLOAT32 ? (double)strtof(text, NULL) : strtod(text, NULL);
        double limit = type == FLOAT32 ? FLT_MIN : DBL_MIN;
        if (!isfinite(n) || (errno == ERANGE && (!n || n > limit)))
            fail("%s literal is out of range", type_name(type));
    } else if (is_integer_type(type) && !has_fractional_literal(number)) {
        uint64_t max = integer_maximum(type);
        if (negative) max = type >= TYPE_UINT8 ? 0 : max + 1;
        uint64_t n = strtoull(text, NULL, 10);
        if (errno == ERANGE || n > max) fail("%s literal is out of range", type_name(type));
    }
}

/* Check only resolved value positions. Contextual literals take their
   width from the destination. Ownership and adapters have separate rules. */
static void discover_destination(Expression *e, Type expected, Class *weak, const char *role) {
    discover(e, expected, weak);
    if (e && expected) check_number(e, base_value_type(expected));
    if (!e || !expected || expected == VOID || expected == OBJECT ||
        expected == WEAK || expected == EMBEDDED || weak) return;
    if (is_null_literal(e)) {
        if (!has_nullable_storage(expected) && !is_native_pointer(expected)) {
            locate(e->token);
            if (role) fail("%s: cannot assign null to %s", role, type_name(expected));
            fail("cannot assign null to %s", type_name(expected));
        }
        return;
    }
    /* A nullable result may reach the destination through indexing, a
       coalescing expression or await, independently of the outer syntax. */
    if (!role && (e->kind == INDEX || e->kind == AWAIT ||
        (e->kind == BINARY && equal(e->token.text, "??")))) {
        Type result = expression_value_type(e);
        if (has_nullable_storage(result) && !has_nullable_storage(expected)) {
            locate(e->token);
            require_value_type(expected, base_value_type(result), 1);
        }
        return;
    }
    if (!meo_context->report && !role) return;
    if (e->kind == VARIABLE && !find_local(e->token.text)) {
        StructType *signature = struct_for_type(base_value_type(expected));
        if (signature && signature->callable_type) return;
        require_variable(NULL, e->token.text);
    }
    if (!role && e->kind != VARIABLE && e->kind != FIELD && e->kind != LITERAL && e->kind != CALL &&
        e->kind != METHOD) return;
    if (e->kind == FIELD && e->callable_target) return;
    Type base = base_value_type(expected);
    if (role && e->kind == SWITCH_EXPRESSION) return; /* each arm has its own destination */
    if (role && e->kind == NEW_OBJECT) {
        locate(e->token);
        fail("%s: expected %s, got a constructor", role, type_name(expected));
    }
    Type actual = expression_value_type(e);
    if (role) {
        locate(e->token);
        Type numeric = numeric_default(e);
        if (numeric && (is_float_type(base) || (is_integer_type(base) && numeric == INTEGER)))
            actual = base;
        if (actual) require_destination_type(expected, base_value_type(actual), has_nullable_storage(actual), role);
        return;
    }
    if (e->kind == LITERAL && e->token.kind == NUMBER &&
        (is_float_type(base) || (is_integer_type(base) && !has_fractional_literal(e))))
        actual = base;
    if (actual == WEAK && has_nullable_storage(expected)) {
        locate(e->token);
        require_value_type(expected, actual, 0);
    }
    if (actual && actual != WEAK && actual != OBJECT)
        require_value_type(expected, base_value_type(actual), has_nullable_storage(actual));
}

static void discover_value(Expression *e, Type expected, Class *weak) {
    discover_destination(e, expected, weak, NULL);
}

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
            if (!is_primitive_scalar(map->key) ||
                (map->value != VOID && !is_primitive_scalar(map->value))) return 0;
        } else if (nested_list(p->list_type)) {
            int child = nested_list_child(p->list_type);
            if (weak_list(p->list_type) || !value_list(child) ||
                !is_primitive_scalar(list_element_type(child))) return 0;
        } else if (p->list_type == LIST_WEAK && p->class_type) continue;
        else if (p->list_type && (!value_list(p->list_type) ||
                   !reply_local_value(list_element_type(p->list_type), extended))) return 0;
    }
    return 1;
}

static void discover_reply(Expression *args, Function *target) {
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

static void verify_replies(void) {
    verify_reply_mode(1);
    verify_reply_mode(2);
}

/* A concrete collection parameter has the same invariant shape whether
   the caller supplied type arguments or inference filled them in. */
static void collection_reference(Expression *input, Class *leaf, int tag, const char *role) {
    if (is_null_literal(input)) return;
    locate(input->token);
    Binding *source = object_binding(input);
    if (!weak_source_compatible(source, leaf, tag))
        fail("incompatible %s: expected %s, got %s", role, reference_type_name(leaf, tag),
             reference_type_name(source->class_type, source->list_type));
}

static void discover_member(Expression *arg, CollectionMember member, int storing,
                            const char *role, const char *operation) {
    if (member.type != WEAK && member.type != EMBEDDED) {
        discover_destination(arg, member.type, NULL, role);
        return;
    }
    discover(arg, member.type, member.referent);
    locate(arg->token);
    if (storing && member.type == EMBEDDED) {
        if (matches_embedded_constructor(arg, member.referent, member.child)) return;
        const char *name = reference_type_name(member.referent, member.child);
        if (equal(role, "list element")) {
            if (arg->kind == NEW_OBJECT && !arg->runtime_type && arg->list_type == member.child)
                fail("embedded list %s requires a constructor for '%s'", operation, name);
            fail("embedded list %s expects %snew %s(...)", operation,
                 equal(operation, "add") ? "" : "an index and ", name);
        }
        if (equal(role, "map value"))
            fail("embedded map %s expects a key and new %s(...)", operation, name);
        fail("embedded collection key expects new %s(...)", name);
    }
    if (is_null_literal(arg)) {
        if (storing) fail("cannot store null in a weak %s", role);
        return;
    }
    if (arg->kind == NEW_OBJECT)
        fail("expected a weak reference for %s, got a constructor", role);
    if (member.child)
        collection_reference(arg, member.referent, member.child, role);
    else
        checked_reference_source(arg, member.referent, member.child);
}

static void discover_set_arguments(Expression *e, int tag) {
    Expression *other = e->arguments, *destination = other->next;
    discover(other, WEAK, NULL);
    collection_reference(other, NULL, tag, "set source");
    discover(destination, WEAK, NULL);
    if (map_type(tag)->key == EMBEDDED)
        embedded_set_destination(tag, destination);
    else
        collection_reference(destination, NULL, tag, "set destination");
}

/* Check the argument itself. An optional field read still names an owned
   slot. A weak result, cast or index observation has no owner to pass. */
static void require_explicit_reference(Expression *arg) {
    if (arg->kind != VARIABLE && arg->kind != FIELD) return;
    const char *name = arg->token.text;
    if (*name == '_') ++name;
    if ((name[0] != 's' && name[0] != 'e') || name[1] != '_') return;
    Binding *source = arg->kind == VARIABLE ? find_local(arg->token.text) : lookup_binding(arg);
    if (source && source->type == EMBEDDED) {
        locate(arg->token);
        fail("embedded argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
    if (source && (source->type == OBJECT || source->closure_owner)) {
        locate(arg->token);
        if (source->runtime_type == RT_NATIVE_RESOURCE)
            fail("strong argument '%s' cannot cross a Meo call boundary; NativeResource does not support local weak aliases",
                 arg->token.text);
        fail("strong argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
}

static void arguments(Expression *args, Function *target, StructType *callable) {
    if ((target && !target->external) || callable)
        for (Expression *a = args; a; a = a->next)
            require_explicit_reference(a);
    if (target && reply_provider(target)) {
        discover_reply(args, target);
        return;
    }
    if (target && target->scoped_borrow) {
        for (Binding *p = target->parameters; p; p = p->next)
            if (p->runtime_type == RT_NATIVE_VIEW)
                fail("borrowed view requires c_reply dispatch");
    }
    if (!args && !meo_context->report)
        return;
    if (target && target->external && meo_context->report) {
        unsigned count = parameter_count(target);
        CallArgument *bound = bind_native_arguments(args, target, count);
        for (unsigned i = 0; i < count; ++i) {
            Binding *p = bound[i].parameter;
            Expression *input = bound[i].input;
            if (p->type == NATIVE_BUFFER_ARG || p->type == NATIVE_CONST_BUFFER_ARG ||
                p->type == NATIVE_BYTE_ARRAY_ARG || p->type == NATIVE_CONST_BYTE_ARRAY_ARG) {
                locate(input->token);
                buffer_argument_binding(bound, i);
            }
            /* A scalar or layout pointer borrows actual local storage. Only
               resource fields have a separate handle-borrowing contract. */
            if (p->native_pointer && !p->native_struct_array && !p->native_erased_pointer &&
                !p->native_string_depth && !p->native_take_policy && !p->native_owned_out &&
                !native_array_element(p->type) && !(p->native_nullable && is_null_literal(input))) {
                Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
                int handle_field = input->kind == FIELD && resolve_field(input)->native_resource_contract.text;
                if (!handle_field && !resource_accessible(local))
                    validate_native_local(p, local, input->token);
            }
            /* Only ordinary scalar inputs have a Meo value expectation.
               Pointer slots, scoped borrows and callbacks use native adapters. */
            Type expected = INVALID;
            if (!p->native_pointer && !p->native_erased_pointer && !p->native_struct_array) {
                if (is_primitive_scalar(p->type))
                    expected = p->type;
                else if (p->type >= C_INT && p->type <= C_UINTMAX_T) {
                    expected = INTEGER;
                    if (native_unsigned_integer_type(p->type)) {
                        Type inferred = hint(input);
                        if (inferred != INTEGER && (inferred || input->kind != NEGATE))
                            expected = TYPE_UINT64;
                    }
                }
            }
            discover_value(input, expected, NULL);
        }
        return;
    }
    if (target && !target->external) {
        unsigned count = parameter_count(target);
        CallArgument *bound = bind_call_arguments(args, target, count);
        for (unsigned i = 0; i < count; ++i) {
            Binding *p = bound[i].parameter;
            if (meo_context->effect_discovery && p->type == WEAK &&
                bound[i].input->kind == VARIABLE) {
                Binding *source = find_local(bound[i].input->token.text);
                if (source && source->type == OBJECT && source->local_owner) {
                    source->local_owner->owner_exposed = 1;
                    if (!sema_reads_only(target))
                        source->local_owner->callback_exposed = 1;
                }
            }
            if (p->type == OBJECT && p->runtime_type == RT_NATIVE_BUFFER) {
                locate(bound[i].input->token);
                buffer_argument_binding(bound, i);
            }
            if (p->resource_mode) {
                /* Transferred fields and call results acquire their final
                   binding during lowering. Check known owners here too. */
                Expression *input = bound[i].input;
                Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
                if (!resource_accessible(local) || local->native_resource_release)
                    resource_argument_binding(bound, i);
            } else {
                discover_value(bound[i].input, p->type, p->class_type);
                if (p->type == WEAK && p->list_type)
                    collection_reference(bound[i].input, p->class_type, p->list_type, "collection argument");
            }
        }
        return;
    }
    CallableParameter *parameter = callable ? callable->callable_parameters : NULL;
    for (Expression *arg = args; arg; arg = arg->next) {
        if (meo_context->report && callable) require_callable_slot(callable, parameter, arg);
        discover_value(arg, parameter ? parameter->type : INVALID, parameter ? parameter->class_type : NULL);
        if (parameter)
            parameter = parameter->next;
    }
    if (meo_context->report && callable) require_callable_slot(callable, parameter, NULL);
}

/* Normalize custom access before sealing specializations. Use ordinary
   method argument staging, weak dispatch, effects and result cleanup. */
static void discover_index(Expression *e, Statement *assignment) {
    discover(e->left, INVALID, NULL);
    IndexAccess access = resolve_index(e, assignment != NULL);
    e->lifetime_class = access.item.child ? NULL : access.item.referent;
    e->lifetime_embedded = !access.method && access.item.type == EMBEDDED;
    if (access.array) {
        discover_value(e->right, INTEGER, NULL);
        if (assignment) discover_value(assignment->value, access.item.type, NULL);
        return;
    }
    Function *method = access.method;
    if (!method) {
        /* Indexed updates find an existing embedded key by identity.
           Only insert constructs a key. Weak keys can be stored on write. */
        int store_key = assignment && access.key.type != EMBEDDED;
        discover_member(e->right, access.key, store_key,
                        access.map ? "map key" : "list index", "index");
        if (assignment && access.item.type == WEAK && is_null_literal(assignment->value)) {
            locate(assignment->value->token);
            fail("cannot assign null to a weak entry; use %s", access.map ? "remove(key)" : "removeAt(index)");
        }
        if (assignment)
            discover_member(assignment->value, access.item, 1,
                            access.map ? "map value" : "list element", "index");
        return;
    }
    e->kind = METHOD;
    e->token.text = method->name.text;
    e->arguments = e->right;
    e->right = NULL;
    if (assignment) {
        if (assignment->assign_if_absent)
            require_conditional_target(NULL);
        e->indexed_write = 1;
        e->arguments->next = assignment->value;
        assignment->kind = INVOKE;
        assignment->destination = NULL;
        assignment->value = e;
    }
    arguments(e->arguments, method, NULL);
    if (meo_context->effect_discovery) {
        Binding *receiver = object_binding(e->left);
        expose_callback_receiver(receiver);
        e->exact_receiver = receiver && sema_effects_exact_receiver(e, receiver);
        CallArgument *bound = method->external ? NULL :
            bind_call_arguments(e->arguments, method, parameter_count(method));
        sema_effects_call(e, method, bound);
    }
    flow_invalidate_receiver();
}

static int builtin_arguments(Expression *e) {
    if (!e->arguments && !meo_context->report && !meo_context->effect_discovery)
        return 0;
    Type receiver_type = hint(e->left);
    if (meo_context->report && primitive_method_result(e, receiver_type)) {
        require_conversion_syntax(e);
        return 1;
    }
    if (is_native_pointer(receiver_type) &&
        (equal(e->token.text, "copyToBuffer") || equal(e->token.text, "copyFromBuffer"))) {
        locate(e->token);
        if (!e->unsafe_context)
            fail("%s.%s requires an unsafe block", type_name(receiver_type), e->token.text);
        if (equal(e->token.text, "copyFromBuffer")) {
            if (receiver_type != NATIVE_PTR) fail("NativeConstPtr cannot copy into native memory");
        } else if (e->arguments && e->arguments->kind == VARIABLE) {
            Binding *buffer = find_local(e->arguments->token.text);
            if (buffer && buffer->runtime_type == RT_NATIVE_BUFFER) require_buffer_write(buffer);
        }
    }
    if (native_conversion_name(e->token.text)) {
        Binding *binding = (e->left->kind == VARIABLE || e->left->kind == FIELD)
                         ? lookup_binding(e->left) : NULL;
        NativeConversion op = resolve_native_conversion(e, binding ? binding->runtime_type : RT_NONE,
                                                        receiver_type);
        if (op) {
            if (op == NATIVE_BOUNDED_COPY && !e->unsafe_context) {
                locate(e->token);
                fail("%s.copyUtf8Z requires an unsafe block",
                     binding && binding->runtime_type == RT_NATIVE_RESOURCE ? "NativeResource" : type_name(receiver_type));
            }
            for (Expression *a = e->arguments; a; a = a->next)
                discover(a, op == NATIVE_BUFFER_WRITE && a == e->arguments ? TEXT : INTEGER, NULL);
            return 1;
        }
    }
    if (receiver_type == TEXT || (is_primitive_scalar(receiver_type) && equal(e->token.text, "toString"))) {
        Function *target = resolve_default_call(e, receiver_type)->declaration;
        Binding *parameter = target ? target->parameters->next : NULL;
        for (Expression *a = e->arguments; a; a = a->next, parameter = parameter->next)
            discover(a, parameter->type, NULL);
        return 1;
    }
    Binding *receiver = lookup_binding(e->left);
    int tag = receiver ? receiver->list_type : 0;
    if (!tag)
        return 0;
    for (Expression *a = e->arguments; a; a = a->next)
        require_explicit_reference(a);
    if (map_or_set_tag(tag) && map_type(tag)->stream_value && equal(e->token.text, "insert")) {
        resolve_builtin_method(e, receiver);
        Expression *factory = e->arguments->next;
        discover(e->arguments, INTEGER, NULL);
        discover(factory->left, INVALID, NULL);
        if (factory->arguments) discover(factory->arguments, INTEGER, NULL);
        return 1;
    }
    locate(e->token);
    BuiltinOperation op = resolve_builtin_method(e, receiver).operation;
    require_collection_arguments(e, tag, op);
    if (op == COLLECTION_SWAP) {
        list_swap_argument(e, receiver);
        discover(e->arguments, WEAK, NULL);
        return 1;
    }
    if (op == COLLECTION_UNION || op == COLLECTION_INTERSECTION || op == COLLECTION_DIFFERENCE) {
        discover_set_arguments(e, tag);
        return 1;
    }
    CollectionShape shape = collection_shape(tag, receiver->class_type);
    int list = list_tag(tag);
    int map = shape.count == 2;
    for (Expression *a = e->arguments; a; a = a->next) {
        int first = a == e->arguments;
        if (op == COLLECTION_JOIN) {
            discover_destination(a, TEXT, NULL, "join separator");
        } else if (list && first && (op == COLLECTION_INSERT || op == COLLECTION_REPLACE ||
                   op == COLLECTION_REMOVE_AT || op == COLLECTION_RESERVE)) {
            discover_destination(a, INTEGER, NULL, op == COLLECTION_RESERVE ? "list capacity" : "list index");
        } else {
            int storing = op == COLLECTION_ADD || op == COLLECTION_INSERT ||
                          (op == COLLECTION_REPLACE && (list || !first));
            const char *role = list ? "list element" : !map ? "set element" : first ? "map key" : "map value";
            if (list && op == COLLECTION_REPLACE && shape.members[0].type == WEAK && is_null_literal(a)) {
                locate(a->token);
                fail("cannot assign null to a weak entry; use removeAt(index)");
            }
            discover_member(a, shape.members[map && !first], storing, role, e->token.text);
        }
    }
    return 1;
}

static void check_coalesce(Expression *e) {
    Type storage = expression_storage_type(e->left);
    if (!optional_slot(e->left, storage)) {
        locate(e->token);
        fail("'?" "?' requires a nullable value on the left");
    }
}

static void check_operand(Expression *input, Type expected) {
    if (is_null_literal(input)) {
        locate(input->token);
        fail("cannot assign null to %s", type_name(expected));
    }
    Type actual = expression_value_type(input);
    if (has_nullable_storage(actual)) {
        locate(input->token);
        require_value_type(expected ? expected : base_value_type(actual), base_value_type(actual), 1);
    }
}

static void discover(Expression *e, Type expected, Class *weak) {
    resolve_final_read(e);
    if (!needs_visit(e)) return;
    semantic_cursor(e);
    locate(e->token);
    if (meo_context->current_class && expected)
        check_class_record(expected, LIST_NONE, e->token);
    Function *target = NULL;
    StructType *callable = NULL;
    switch (e->kind) {
    case VARIABLE:
        {
            Binding *reference = find_local(e->token.text);
            e->lifetime_id = reference && !e->token.qualified ? reference->id : NULL;
            if (e->lifetime_id && !reference->list_type)
                e->lifetime_class = flow_read(reference)->class_type;
            if (reference)
                semantic_observe(MEO_SEMANTIC_LOCAL_REFERENCE, &e->token,
                                 reference->type, reference->id, NULL);
        }
        callable = struct_for_type(expected);
        if (callable && callable->callable_type && !find_local(e->token.text))
            resolve_callable_reference(e, callable, NULL);
        else if (e->type_arguments && !e->specialization && !e->token.generic_type)
            fail("explicit type arguments require a generic function reference or call");
        return;
    case LAMBDA: {
        callable = struct_for_type(expected);
        if (e->lambda->task_body && weak && weak->task_result)
            analyze_task_closure(e->lambda, weak->task_result);
        else if (!e->lambda->task_body && callable && callable->callable_type)
            analyze_closure(e->lambda, callable);
        if (meo_context->effect_discovery) {
            if (e->lambda->task_body && weak && weak->task_result)
                sema_effects_task(e->lambda);
            sema_effects_enter_function_scope(e->lambda);
        }
        if (meo_context->current_class)
            check_method_records(e->lambda);
        SemanticScope scope = enter_lambda_scope(e->lambda);
        if (callable && callable->callable_type)
            discover_block(e->lambda->body, callable->callable_result, callable->callable_result_class);
        else
            discover_block(e->lambda->body, weak ? weak->task_result : INVALID, NULL);
        restore_scope(scope);
        if (meo_context->effect_discovery) sema_effects_leave_function_scope();
        return;
    }
    case CALL: {
        Binding *local;
        if (e->left && e->left->kind == VARIABLE) {
            Binding *callee_local = find_local(e->left->token.text);
            e->left->lifetime_id = callee_local && !e->left->token.qualified ? callee_local->id : NULL;
            if (callee_local)
                semantic_observe(MEO_SEMANTIC_LOCAL_REFERENCE,
                                 &e->left->token, callee_local->type,
                                 callee_local->id, NULL);
        }
        if (e->left && e->left->kind != VARIABLE)
            discover(e->left, INVALID, NULL);
        callable = callable_receiver(e, &local);
        if (callable)
            break;
        if (meo_context->report) require_callable_local(local);
        Token name = e->left && e->left->kind == VARIABLE ? e->left->token : e->token;
        StructType *structure = find_struct(name);
        if (structure) {
            if (meo_context->current_class)
                check_class_record(structure->type, LIST_NONE, name);
            if (meo_context->report) require_constructible(structure);
            if (meo_context->report) require_positional_arguments(e);
            Binding *field = structure->fields;
            for (Expression *arg = e->arguments; arg; arg = arg->next) {
                if (meo_context->report) require_field_argument(structure, field, arg);
                discover_value(arg, field ? field->type : INVALID, field ? field->class_type : NULL);
                if (field)
                    field = field->next;
            }
            if (meo_context->report) require_field_argument(structure, field, NULL);
            return;
        }
        target = local ? find_function_call(e) : resolve_call_target(e, NULL, expected, weak, 1);
        if (meo_context->report) target = require_function_target(e, target);
        break;
    }
    case INDEX:
        discover_index(e, NULL);
        return;
    case METHOD:
        if (indexed_stream_map(e)) {
            discover(e->left->left, INVALID, NULL);
            discover(e->left->right, INTEGER, NULL);
            resolve_builtin_method(e, indexed_stream_map(e));
            discover(e->arguments, INVALID, NULL);
            for (Expression *a = e->arguments->next; a; a = a->next)
                discover(a, INTEGER, NULL);
            if (meo_context->effect_discovery) sema_effects_suspension(e->token.text);
            flow_invalidate_receiver();
            return;
        }
        discover(e->left, INVALID, NULL);
        {
            Binding *channel = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
            if (!channel && e->left->kind == VARIABLE) {
                StructType *type = find_struct(e->left->token);
                Type input = type && type->enum_type ? enum_integer_input(e) : INVALID;
                if (input) {
                    require_visible(e->left->token, type->exported);
                    if (is_null_literal(e->arguments))
                        fail("enum conversion requires a non-null %s", type_name(input));
                    discover_value(e->arguments, input, NULL);
                    flow_invalidate_receiver();
                    return;
                }
            }
            StructType *receiver_layout = struct_for_type(channel ? channel->type : hint(e->left));
            if (receiver_layout && receiver_layout->enum_type) {
                /* User methods need the same argument and effect analysis as
                   other calls. Only intrinsic enum operations stop here. */
                Function *method = find_struct_method(receiver_layout, e->token.text);
                if (method && !method->static_method) {
                    target = resolve_struct_method(e, receiver_layout);
                    break;
                }
                if (enum_integer_result(e)) return;
                for (Expression *arg = e->arguments; arg; arg = arg->next)
                    discover(arg, INVALID, NULL);
                flow_invalidate_receiver();
                return;
            }
            StructType *endpoint = receiver_layout && receiver_layout->endpoint_message ? receiver_layout : NULL;
            if (endpoint || (channel && channel->class_type && channel->class_type->channel_message)) {
                locate(e->token);
                require_channel_operation(e, channel, endpoint);
                if (meo_context->effect_discovery) sema_effects_builtin_method(e);
                if (endpoint && endpoint->sender) {
                    Expression *arg = e->arguments;
                    Type message = endpoint->endpoint_message->type;
                    if (meo_context->report) {
                        locate(arg->token);
                        Binding *input = arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
                        if (input) require_value_binding(input);
                    }
                    discover_value(arg, message, NULL);
                }
                flow_invalidate_receiver();
                return;
            }
        }
        if (equal(e->token.text, "create") && e->left->kind == FIELD) {
            Binding *field = resolve_field(e->left);
            if (field->callable_signature) {
                discover(e->arguments, field->callable_signature->type, NULL);
                return;
            }
        }
        if (meo_context->report) locate(e->token);
        Type receiver_type = hint(e->left);
        if (receiver_type == TEXT || is_numeric_type(receiver_type) || receiver_type == CHAR4)
            check_operand(e->left, receiver_type);
        if (builtin_arguments(e)) {
            if (meo_context->effect_discovery) sema_effects_builtin_method(e);
            flow_invalidate_receiver();
            return;
        }
        target = lookup_result_method(e);
        if (target)
            target = resolve_call_target(e, target, expected, weak, 1);
        break;
    case FIELD: {
        discover(e->left, INVALID, NULL);
        Class *base = e->left->lifetime_class;
        if (base) {
            Binding *member = find_field(base, e->token.text);
            e->lifetime_embedded = member && member->type == EMBEDDED;
            e->lifetime_class = member && !member->list_type ? member->class_type : NULL;
        }
        if (equal(e->token.text, "value") && e->left->kind == VARIABLE) {
            Binding *local = find_local(e->left->token.text);
            StructType *s = local ? struct_for_type(local->type) : NULL;
            if (s && s->receive_payload) {
                locate(e->token);
                require_received(local);
            }
        }
        if (meo_context->effect_discovery && e->left->kind == VARIABLE &&
            !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type) {
                Binding *field = find_static_field(class_type, e->token.text);
                if (field) e->static_access = field;
            }
        }
        callable = struct_for_type(expected);
        if (callable && callable->callable_type)
            resolve_callable_reference(e, callable, NULL);
        return;
    }
    case NEW_OBJECT:
        if (meo_context->current_class && e->list_type)
            check_class_record(OBJECT, e->list_type, e->token);
        if (weak && !e->list_type && !e->runtime_type && !e->token.generic_type) {
            Token name;
            TypeArgument *args;
            if (generic_type_parts(OBJECT, weak, &name, &args) &&
                same_declaration_name(name, e->token))
                e->token = inferred_type_use(e->token, args);
        }
        if (!e->list_type && !e->runtime_type) {
            Class *owner = require_class(e->token);
            target = class_constructor(owner, e->arguments);
            if (meo_context->report && !target && !owner->channel_message && !owner->task_result)
                require_default_constructor(e->arguments);
        } else if (meo_context->report && e->list_type) {
            require_default_constructor(e->arguments);
        }
        break;
    case SWITCH_EXPRESSION: {
        discover(e->left, INVALID, NULL);
        validate_switch(e->left, e->switch_arms, 1);
        FlowArms scope = flow_begin_arms(e->left, e->switch_arms);
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
            discover(arm->pattern->constant, hint(e->left), NULL);
            flow_enter_arm(&scope, arm->pattern);
            discover_value(arm->result, expected, weak);
            flow_leave_arm(&scope, FLOW_NEXT);
        }
        return;
    }
    case LOGICAL_NOT:
        discover(e->left, BOOL, NULL);
        check_operand(e->left, BOOL);
        return;
    case NEGATE:
        discover(e->left, expected, NULL);
        check_operand(e->left, INVALID);
        return;
    case AWAIT:
        if (meo_context->effect_discovery) sema_effects_suspension("await");
        discover(e->left, INVALID, NULL);
        if (meo_context->effect_discovery) flow_invalidate_receiver();
        return;
    case BINARY: {
        if (e->coalesce_throw_line) {
            discover(e->left, nullable_type(base_value_type(expected)), NULL);
            check_coalesce(e);
            int live = meo_context->current_this_live;
            discover(e->right, INVALID, NULL);
            meo_context->current_this_live = live;
            return;
        }
        if (short_circuit(e)) {
            discover(e->left, BOOL, NULL);
            check_operand(e->left, BOOL);
            FlowState saved = flow_begin_rhs(e);
            discover(e->right, BOOL, NULL);
            check_operand(e->right, BOOL);
            flow_restore(saved);
            return;
        }
        Type operand = inference_hint(e->left);
        if (!operand)
            operand = inference_hint(e->right);
        if (!operand && !comparison(e->token.text))
            operand = expected;
        Type left = operand;
        if (equal(e->token.text, "??")) {
            if (!operand)
                operand = numeric_default(e->right);
            left = nullable_type(base_value_type(operand));
        }
        discover(e->left, left, NULL);
        int equality = equal(e->token.text, "==") || equal(e->token.text, "!=");
        int fallback = equal(e->token.text, "??");
        if (fallback) check_coalesce(e);
        if (!equality && !fallback) check_operand(e->left, INVALID);
        if (left) check_number(e->left, base_value_type(left));
        discover(e->right, operand, NULL);
        if (!equality && !fallback) check_operand(e->right, INVALID);
        if (equality && (is_null_literal(e->left) || is_null_literal(e->right))) {
            Expression *other = is_null_literal(e->left) ? e->right : e->left;
            Type storage = expression_storage_type(other);
            if (!optional_slot(other, storage) && storage != WEAK && storage != EMBEDDED &&
                !is_native_pointer(storage)) {
                locate(e->token);
                fail("null comparison requires a nullable value");
            }
        }
        if (operand) check_number(e->right, base_value_type(operand));
        if (comparison(e->token.text) && !is_null_literal(e->left) && !is_null_literal(e->right)) {
            Type lhs = e->left->kind == LITERAL ? expression_value_type(e->left) : hint(e->left);
            if (lhs == WEAK || lhs == EMBEDDED ||
                ((lhs == BOOL || lhs == CHAR4) && (*e->token.text == '<' || *e->token.text == '>'))) {
                locate(e->token);
                fail("operator '%s' cannot compare %s", e->token.text, type_name(lhs));
            }
        }
        /* Probing for concatenation earlier can specialize generic operands
           at the default literal width before they receive their context. */
        if (equal(e->token.text, "+") && (operand == TEXT || hint(e->left) == TEXT || hint(e->right) == TEXT))
            e->text_concatenation = 1;
        return;
    }
    default:
        discover(e->left, e->kind == NEGATE ? expected : INVALID, NULL);
        discover(e->right, INTEGER, NULL);
        break;
    }
    /* Also catch temporaries, such as readRow().v_id, with no record local. */
    if (e->kind == CALL || e->kind == METHOD)
        e->lifetime_class = callable ? callable->callable_result_class : weak_result_class(target);
    if (e->kind == CAST) e->lifetime_class = find_class(e->token);
    if (meo_context->current_class && (target || callable))
        check_class_record(target ? target->type : callable->callable_result, LIST_NONE, e->token);
    if (meo_context->effect_discovery) {
        if (e->kind == CALL) {
            if (callable) {
                sema_effects_callable(e, callable);
            } else if (target) {
                CallArgument *bound = target->external ? NULL :
                    bind_call_arguments(e->arguments, target, parameter_count(target));
                sema_effects_call(e, target, bound);
            }
        } else if (e->kind == METHOD) {
            /* Enum members are values, not managed fields. Analyze the
               declared method below without probing a collection receiver. */
            if (!target || !target->struct_owner)
                sema_effects_builtin_method(e);
            if (target) {
                if (target->owner && !target->static_method && !target->struct_owner) {
                    Binding *receiver = object_binding(e->left);
                    expose_callback_receiver(receiver);
                    e->exact_receiver = receiver && sema_effects_exact_receiver(e, receiver);
                }
                CallArgument *bound = target->external ? NULL :
                    bind_call_arguments(e->arguments, target, parameter_count(target));
                sema_effects_call(e, target, bound);
            }
        } else if (e->kind == NEW_OBJECT && target) {
            CallArgument *bound = target->external ? NULL :
                bind_call_arguments(e->arguments, target, parameter_count(target));
            sema_effects_call(NULL, target, bound);
        }
    }
    if (target && (e->kind == CALL || e->kind == METHOD ||
                   e->kind == NEW_OBJECT)) {
        const Token *reference_token = &e->token;
        if (e->kind == CALL && e->left && e->left->kind == VARIABLE)
            reference_token = &e->left->token;
        semantic_observe(MEO_SEMANTIC_FUNCTION_REFERENCE, reference_token,
                         target->type, target, NULL);
    }
    arguments(e->arguments, target, callable);
    if (flow_receiver_boundary(e)) flow_invalidate_receiver();
}


static FlowRoutes discover_sequence(Statement *body, Type result, Class *result_class) {
    FlowRoutes routes = FLOW_NEXT;
    Binding *outer = meo_context->locals;
    for (Statement *s = body; s; s = s->next) {
        FlowRoutes nested = FLOW_NEXT;
        locate(s->token);
        if (meo_context->effect_discovery) sema_effects_set_statement(s);
        if (s->kind == INVOKE && s->value && s->value->kind == CALL &&
            equal(s->value->token.text, "yield") && !s->value->token.qualified &&
            !find_function(s->value->token) && !find_local("yield")) {
            if (meo_context->effect_discovery) {
                sema_effects_suspension("yield");
                flow_invalidate_receiver();
            }
            if (s->value->arguments) discover(s->value->arguments, INTEGER, NULL);
            routes = flow_append(routes, s->kind, nested);
            continue;
        }
        switch (s->kind) {
        case DECLARE:
        case OWN:
        case OBSERVE: {
            Class *owner = NULL;
            Type type = declaration_type(s, &owner);
            if (meo_context->current_class)
                check_class_record(type, s->list_type, s->token);
            Class *actual = owner;
            if (s->kind == OWN && owner && s->constructor.text) {
                if (!s->list_type && !s->runtime_type) {
                    actual = require_class(s->constructor);
                    if (meo_context->report) require_concrete(actual);
                    if (!s->copy_constructor && !is_subclass(actual, owner))
                        fail("constructor must match class '%s'", owner->name.text);
                }
                semantic_observe(MEO_SEMANTIC_CLASS_REFERENCE, &s->constructor,
                                 INVALID, actual, NULL);
            }
            if (meo_context->effect_discovery && s->kind == OWN && owner && !s->list_type) {
                s->resource_class = actual;
                if (meo_context->report) {
                    /* Analysis has no lowering pass to record every alias.
                       Prove field stability before using an initial closed state. */
                    s->owner_exposed = 1;
                    if (actual == owner && !owner->constructor && !owner->base) s->local_class = owner;
                }
            }
            if (meo_context->report && s->kind == OBSERVE && s->list_type &&
                s->value && s->value->kind == VARIABLE)
                checked_reference_source(s->value, owner, s->list_type);
            ReadyOp *factory_op = NULL;
            if ((meo_context->effect_discovery || meo_context->report) &&
                s->kind == OWN && ready_owner(s->runtime_type)) {
                Expression *e = s->value;
                Binding *source = e->kind == METHOD && e->left->kind == VARIABLE ?
                    find_local(e->left->token.text) : NULL;
                ReadyOp *op = source && source->type == OBJECT && ready_owner(source->runtime_type) ?
                    ready_operation(NULL, source->runtime_type, e->token.text) :
                    e->kind == CALL ? ready_operation(token_module(e->token), RT_NONE, e->token.text) : NULL;
                if (op && ready_waits(op) && meo_context->effect_discovery)
                    sema_effects_suspension(op->name);
                if (meo_context->report && e->kind == CALL && op) factory_op = op;
            }
            if (meo_context->effect_discovery && s->kind == OBSERVE &&
                s->value && s->value->kind == VARIABLE) {
                Binding *source = find_local(s->value->token.text);
                if (source && source->type == OBJECT && source->local_owner) {
                    source->local_owner->owner_exposed = 1;
                    source->local_owner->callback_exposed = 1;
                }
            }
            Binding *view_source = NULL;
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_VIEW && s->value &&
                s->value->arguments && s->value->arguments->kind == VARIABLE) {
                view_source = find_local(s->value->arguments->token.text);
                if (view_source && view_source->runtime_type == RT_NATIVE_RESOURCE && !s->value->unsafe_context) {
                    locate(s->constructor);
                    fail("NativeView of NativeResource requires an unsafe block and a native extent/lifetime contract");
                }
            }
            Function *callback_stop = NULL;
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_CALLBACK && s->value) {
                if (!s->value->unsafe_context) {
                    locate(s->token);
                    fail("NativeCallback construction requires an unsafe block");
                }
                if (meo_context->effect_discovery) {
                    Expression *start = s->value->arguments;
                    Expression *stop = start ? start->next : NULL;
                    if (start && start->kind == VARIABLE && stop && stop->kind == VARIABLE) {
                        Function *provider = find_function_with_arity(start->token, 3);
                        callback_stop = find_function_with_arity(stop->token, 1);
                        if (provider && provider->external) sema_effects_native(provider);
                        if (callback_stop && callback_stop->external) sema_effects_native(callback_stop);
                    }
                }
                Expression *event = s->value->arguments;
                for (int i = 0; i < 2 && event; ++i) event = event->next;
                Binding *listener = event && event->kind == VARIABLE && !event->token.qualified &&
                                    !event->type_arguments ? find_local(event->token.text) : NULL;
                if (listener && listener->closure_owner && listener->local_owner) {
                    locate(event->token);
                    Expression *init = listener->local_owner->value;
                    Function *body = init && init->kind == LAMBDA ? init->lambda : NULL;
                    if (!body || !body->closure_signature || body->task_body || body->isolate_body ||
                        body->type != VOID || parameter_count(body) != 1 || body->parameters->type != INTEGER)
                        fail("NativeCallback requires an owned void (int64) closure");
                    event->callable_target = body;
                    semantic_observe(MEO_SEMANTIC_LOCAL_REFERENCE, &event->token, listener->type, listener->id, NULL);
                }
            }
            if (factory_op) {
                // Direct readiness factories have provider signatures, not Function entries.
                Expression *call = s->value;
                locate(call->token);
                if (call->weak_access || call->type_arguments ||
                    (call->left && (call->left->kind != VARIABLE || call->left->type_arguments ||
                                    find_local(call->left->token.text))))
                    fail("%s requires a direct initializer", s->class_name.text);
                if (factory_op->creates != s->runtime_type)
                    fail("%s requires a direct factory initializer", s->class_name.text);
                require_positional_arguments(call);
                Expression *arg = call->arguments;
                ReadyParameter *param = factory_op->parameters;
                unsigned count = factory_op->typed ? factory_op->arity : 2;
                for (unsigned i = 0; i < count; ++i) {
                    if (!arg) fail("%s expects %u factory arguments", factory_op->name, count);
                    Type expected = param ? param->type : (i == 0 ? TEXT : INTEGER);
                    discover_value(arg, expected, NULL);
                    if (param) param = param->next;
                    arg = arg->next;
                }
                if (arg && ready_waits(factory_op)) {
                    discover_value(arg, INTEGER, NULL);
                    arg = arg->next;
                }
                if (arg) fail("too many arguments for %s", factory_op->name);
            } else if (s->copy_constructor) {
                class_copy_source(s, owner);
                if (s->copy_fallback) discover(s->copy_fallback, OBJECT, owner);
            } else if (s->kind == OWN && s->constructor.text &&
                       (meo_context->report || meo_context->effect_discovery || needs_expression(s->value))) {
                Function *ctor = actual && !s->list_type ? class_constructor(actual, s->value->arguments) : NULL;
                if (meo_context->report && !ctor && !s->runtime_type &&
                    !(owner && (owner->channel_message || owner->task_result)))
                    require_default_constructor(s->value->arguments);
                if (meo_context->effect_discovery && ctor) {
                    CallArgument *bound = ctor->external ? NULL :
                        bind_call_arguments(s->value->arguments, ctor, parameter_count(ctor));
                    sema_effects_constructor_call(s->value, ctor, bound);
                }
                arguments(s->value->arguments, ctor, NULL);
            } else if (s->kind == DECLARE)
                discover_value(s->value, type, owner);
            else
                discover(s->value, type, owner);
            Function *release = NULL;
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_RESOURCE && s->value && s->value->arguments) {
                Expression *factory = s->value->arguments;
                if (factory->kind != TRANSFER) {
                    Function *opener;
                    release = resolve_resource_factory(s, &opener);
                    if (meo_context->effect_discovery && opener) sema_effects_native(opener);
                } else if (factory->left->kind == VARIABLE) {
                    Binding *source = find_local(factory->left->token.text);
                    require_resource_transfer(source, "NativeResource move requires transfer of a strong NativeResource local");
                    release = source->native_resource_release;
                } else if (factory->left->kind == FIELD) {
                    release = resolve_field(factory->left)->native_resource_release;
                } else if (factory->left->kind == CALL || factory->left->kind == METHOD) {
                    /* A transferred result carries its declared release contract.
                       runAsync needs the pointee during analysis, before lowering. */
                    Expression *input = factory->left;
                    Function *callee = input->kind == CALL ? find_function_call(input) : lookup_result_method(input);
                    if (callee)
                        release = callee->result_release;
                }
            }
            if (s->kind == OWN && (release || (actual && actual->constructor)))
                flow_invalidate_receiver();
            if (meo_context->effect_discovery && s->kind == OWN &&
                s->runtime_type == RT_NATIVE_RESOURCE && release)
                sema_effects_native(release);
            if (meo_context->effect_discovery && s->kind == OWN && !s->runtime_type)
                sema_effects_destroy(actual, s->list_type, !s->list_type);
            bind_declaration(s, type, owner);
            flow_local_initializer(meo_context->locals, s->value);
            if (view_source)
                meo_context->locals->native_resource_const = native_view_readonly(view_source);
            if (s->kind == OWN && meo_context->locals &&
                (meo_context->effect_discovery || meo_context->locals->closure_owner))
                meo_context->locals->local_owner = s;
            if (callback_stop)
                meo_context->locals->native_resource_release = callback_stop;
            if (release)
                bind_resource_contract(meo_context->locals, release);
            break;
        }
        case THROW: {
            discover(s->value, INVALID, NULL);
            StructType *exception = struct_for_type(expression_value_type(s->value));
            if (!exception || !exception->exception_type) {
                locate(s->token);
                fail("throw requires an exception value");
            }
            break;
        }
        case RETURN:
            validate_return_ownership(s->value);
            discover_value(s->value, result, result_class);
            if ((result == WEAK || (struct_for_type(result) && struct_for_type(result)->callable_type)) &&
                flow_local_target(s->value)) {
                locate(s->value->token);
                fail("cannot return a %s whose owner expires on return",
                     result == WEAK ? "weak reference" : "callable");
            }
            break;
        case ASSIGN: {
            Expression *dest = s->destination;
            if (meo_context->report && dest->kind == INDEX && s->assign_if_absent)
                require_conditional_target(NULL);
            if (dest->kind == INDEX) {
                discover_index(dest, s);
                break;
            }
            discover(dest, INVALID, NULL);
            if (dest->final_read) fail("cannot assign to module final");
            Binding *binding = dest->kind == VARIABLE ? find_local(dest->token.text) : NULL;
            int visit = needs_visit(s->value);
            if (dest->kind == FIELD && (meo_context->current_this_live || visit || meo_context->report))
                binding = resolve_field(dest);
            if (binding && binding->native_resource_contract.text && s->value->kind == NEW_OBJECT &&
                s->value->runtime_type == RT_NATIVE_RESOURCE) {
                Function *opener = resolve_resource_field_factory(s->value, binding);
                if (meo_context->effect_discovery) {
                    sema_effects_native(opener);
                    sema_effects_native(binding->native_resource_release);
                }
            }
            if (meo_context->report) {
                if (dest->kind == FIELD) {
                    require_field_write(dest, binding);
                }
                else {
                    binding = assignment_local(s);
                    if (!(resource_owner(binding) && s->value->kind == TRANSFER))
                        require_local_write(binding);
                }
                if (s->value->kind == TRANSFER && binding &&
                    (resource_owner(binding) || binding->native_resource_contract.text)) {
                    Expression *input = s->value->left;
                    if (same_resource_place(dest, input))
                        fail("cannot transfer a NativeResource to itself");
                    Binding *from = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
                    if (from && from->native_resource_release && binding->native_resource_release &&
                        from->native_resource_release != binding->native_resource_release)
                        fail("NativeResource release contracts do not match");
                }
                if (s->assign_if_absent) require_conditional_target(binding);
            }
            if (visit)
                discover_value(s->value, binding ? binding->type : INVALID, binding ? binding->class_type : NULL);
            if (meo_context->report && binding && binding->type == EMBEDDED && binding->class_type &&
                !binding->runtime_type && !binding->list_type && !binding->class_type->task_result &&
                !binding->callable_signature && !(s->value->kind == LITERAL && equal(s->value->token.text, "null"))) {
                if (!matches_embedded_constructor(s->value, binding->class_type, 0))
                    fail("embedded field '%s' requires new %s() or null", binding->name, binding->class_type->name.text);
                construction_type(s->value, binding->class_type, 0);
            }
            if (binding && binding->type == EMBEDDED) {
                if (meo_context->effect_discovery && !binding->runtime_type)
                    sema_effects_destroy(binding->class_type, binding->list_type, 0);
                flow_invalidate_receiver();
            }
            if (meo_context->effect_discovery && binding && binding->type == WEAK &&
                s->value && s->value->kind == VARIABLE) {
                Binding *source = find_local(s->value->token.text);
                if (source && source->type == OBJECT && source->local_owner) {
                    source->local_owner->owner_exposed = 1;
                    source->local_owner->callback_exposed = 1;
                }
            }
            flow_stored(s);
            break;
        }
        case WHILE: case FOR_IN: {
            if (s->kind == FOR_IN) {
                discover(s->value, INVALID, NULL);
                resolve_iteration(s, &meo_context->next_iteration_id);
                if (s->kind == BLOCK) {
                    nested = discover_sequence(s->body, result, result_class);
                    break;
                }
            }
            FlowPlan plan = flow_plan_control(s);
            if (s->kind == WHILE) {
                discover(s->value, BOOL, NULL);
                check_operand(s->value, BOOL);
            }
            flow_enter_region(plan.body);
            Binding *before = meo_context->locals;
            if (s->kind == FOR_IN) bind_iteration(s);
            discover_block(s->body, result, result_class);
            flow_pop_locals(before);
            nested = flow_finish_control(plan);
            break;
        }
        case SUPER:
            if (meo_context->effect_discovery && meo_context->current_class &&
                meo_context->current_class->base && meo_context->current_class->base->constructor) {
                Function *base_ctor = class_constructor(meo_context->current_class->base, s->value->arguments);
                CallArgument *bound = base_ctor->external ? NULL :
                    bind_call_arguments(s->value->arguments, base_ctor, parameter_count(base_ctor));
                sema_effects_call(NULL, base_ctor, bound);
            }
            arguments(s->value->arguments, meo_context->current_class && meo_context->current_class->base ?
                      class_constructor(meo_context->current_class->base, s->value->arguments) : NULL, NULL);
            break;
        case IF: {
            discover(s->value, BOOL, NULL);
            check_operand(s->value, BOOL);
            FlowBranch branch = flow_begin_if(s->value);
            FlowRoutes yes = discover_sequence(s->body, result, result_class);
            flow_begin_else(&branch);
            FlowRoutes no = discover_sequence(s->alternative, result, result_class);
            nested = flow_end_if(branch, yes, no);
            break;
        }
        case BLOCK:
            if (meo_context->effect_discovery && s->atomic_block) sema_effects_enter_atomic();
            nested = discover_sequence(s->body, result, result_class);
            if (meo_context->effect_discovery && s->atomic_block) sema_effects_leave_atomic();
            break;
        case SWITCH: {
            discover(s->value, INVALID, NULL);
            validate_switch(s->value, s->switch_arms, 0);
            FlowPlan plan = flow_plan_control(s);
            FlowArms scope = flow_begin_arms(s->value, s->switch_arms);
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next) {
                discover(arm->pattern->constant, INVALID, NULL);
                flow_enter_arm(&scope, arm->pattern);
                FlowRoutes exits = discover_sequence(arm->body, result, result_class);
                flow_leave_arm(&scope, exits);
            }
            nested = flow_finish_switch(plan);
            break;
        }
        case TRY: {
            /* Resolve the protected body once before analyzing its exits.
               Handlers need the actual iteration plans and expanded cursors.
               Keep declaration identities, but replay flow from try entry. */
            FlowState entry = flow_snapshot();
            int live = meo_context->current_this_live;
            flow_invalidate_receiver();
            discover_sequence(s->body, result, result_class);
            flow_restore(entry);
            meo_context->current_this_live = live;
            FlowPlan plan = flow_plan_control(s);
            for (CatchClause *c = s->catches; c; c = c->next) {
                flow_enter_handler(plan, c);
                Binding *before = meo_context->locals;
                bind_catch(c);
                discover_sequence(c->body, result, result_class);
                flow_pop_locals(before);
            }
            flow_enter_region(plan.cleanup);
            if (meo_context->effect_discovery) sema_effects_enter_finally();
            discover_sequence(s->finally_body, result, result_class);
            if (meo_context->effect_discovery) sema_effects_leave_finally();
            nested = flow_finish_control(plan);
            break;
        }
        default:
            discover(s->value, INVALID, NULL);
            if (s->body) discover_block(s->body, result, result_class);
            break;
        }
        routes = flow_append(routes, s->kind, nested);
    }
    flow_pop_locals(outer);
    return routes;
}

static FlowRoutes discover_block(Statement *body, Type result, Class *result_class) {
    FlowState entry = flow_snapshot();
    FlowRoutes routes = discover_sequence(body, result, result_class);
    flow_end_scope(entry);
    return routes;
}

static void visit_function(Function *function) {
    if (!function || function->generic_template || function->abstract_method || function->external)
        return;
    if (function->generic_origin)
        validate_parameters(function);
    if (!meo_context->report && !meo_context->effect_discovery &&
        !function->generic_origin && !needs_block(function->body))
        return;
    if (meo_context->effect_discovery) sema_effects_begin_function(function);
    Function *previous_function = meo_context->semantic_function;
    meo_context->semantic_function = function;
    reset_bindings();
    meo_context->current_class = function->owner;
    meo_context->current_struct = function->struct_owner;
    if (meo_context->current_struct && !function->static_method)
        bind_receiver(function, meo_context->current_struct->type);
    if (meo_context->current_class && !function->static_method) {
        meo_context->current_this_live = !class_initializer(function);
        bind_receiver(function, meo_context->current_this_live ? WEAK : OBJECT);
    }
    Specialization *previous = set_specialization_context(function->generic_instance ? function->generic_instance :
        meo_context->current_class ? meo_context->current_class->generic_instance : meo_context->current_struct ? meo_context->current_struct->generic_instance : NULL);
    bind_parameters(function);
    /* Lowering invokes a zero-argument base even for a synthesized
       constructor with no statements. Record it before the first site. */
    if (meo_context->effect_discovery && class_initializer(function) &&
        function->owner->base && (!function->body || function->body->kind != SUPER)) {
        Function *base = class_constructor(function->owner->base, NULL);
        if (base && !base->parameters) sema_effects_call(NULL, base, NULL);
    }
    if (class_initializer(function)) prepare_final_fields(function);
    FlowRoutes routes = discover_block(function->body, function->type, function->result_class);
    if (class_initializer(function))
        verify_final_fields(function->owner->fields, function);
    if (function->type != VOID && (routes & FLOW_NEXT)) {
        locate(function->name);
        fail("function '%s' must return %s", function->name.text, type_name(function->type));
    }
    if (meo_context->effect_discovery) sema_effects_end_function();
    meo_context->semantic_function = previous_function;
    set_specialization_context(previous);
}

void discover_specializations(void) {
    meo_context->next_iteration_id = 0;
    StructType **structure = &meo_context->struct_layouts;
    Class **owner = &meo_context->classes;
    Function **function = &meo_context->functions;
    /* All three lists grow as bodies are specialized. Check dispatch again
       after visiting new classes, even if their interface roots are old. */
    for (;;) {
        if (*structure) {
            StructType *type = *structure;
            for (Function *m = type->methods; m; m = m->next)
                visit_function(m);
            structure = &type->layout_next;
        } else if (*owner) {
            Class *type = *owner;
            meo_context->current_class = type;
            meo_context->current_struct = NULL;
            reset_bindings();
            Specialization *previous = set_specialization_context(type->generic_instance);
            for (Binding *field = type->static_fields; field; field = field->next) {
                if (meo_context->effect_discovery) sema_effects_enter_static(field);
                discover_value(field->initializer, field->type, field->class_type);
                if (meo_context->effect_discovery && field->initializer &&
                    field->initializer->kind == NEW_OBJECT && !field->initializer->list_type &&
                    !field->initializer->runtime_type) {
                    Class *actual = reference_class(field->initializer->token, 0);
                    if (actual && actual->constructor)
                        field->initializer->direct_call = class_constructor(actual, field->initializer->arguments);
                }
                if (meo_context->effect_discovery) sema_effects_leave_static();
            }
            set_specialization_context(previous);
            for (Function *ctor = type->constructor; ctor; ctor = ctor->next_constructor)
                visit_function(ctor);
            for (Function *m = type->methods; m; m = m->next)
                visit_function(m);
            owner = &type->next;
        } else if (*function) {
            visit_function(*function);
            function = &(*function)->next;
        } else if (!prepare_dispatches()) {
            break;
        }
    }
    reset_bindings();
    meo_context->current_class = NULL;
    meo_context->current_struct = NULL;
    verify_replies();
    /* Discard provisional proofs before final flow validation. Even a
       previously safe interface can acquire a throwing implementation. */
    for (Class *type = meo_context->classes; type; type = type->next)
        type->cursor_effect = 0;
}
