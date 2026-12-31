#include "sema_discovery.h"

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

/* Only speculative flow queries may skip copying a plain expression.
   The full semantic walk always visits every concrete body. */
static int needs_block(Statement *body);

static int scan_expression(Expression *e) {
    if (!e)
        return 0;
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
    if (scan_expression(e->left) || scan_expression(e->right))
        return 1;
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (scan_expression(arg))
            return 1;
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
        if (scan_expression(arm->result) || scan_expression(arm->pattern->constant))
            return 1;
    return e->lambda && needs_block(e->lambda->body);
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
    return expression_value_type(scan_expression(subject) ? probe_copy(subject) : subject);
}

static int needs_block(Statement *body) {
    for (Statement *s = body; s; s = s->next) {
        if (s->copy_constructor || s->kind == FOR_IN || scan_expression(s->value) || scan_expression(s->destination) ||
            needs_block(s->body) || needs_block(s->alternative) || needs_block(s->finally_body))
            return 1;
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            if (needs_block(arm->body) || scan_expression(arm->pattern->constant))
                return 1;
        for (CatchClause *c = s->catches; c; c = c->next)
            if (needs_block(c->body))
                return 1;
    }
    return 0;
}

/* A nested callable has its own result even inside a resource factory.
   Pass this by value so no outer release contract leaks into its body. */
typedef struct {
    Type type;
    Class *referent;
    Function *release;
} ReturnTarget;

static FlowRoutes discover_block(Statement *body, ReturnTarget target);

void discover(Expression *e, Type expected, Class *weak) {
    resolve_final_read(e);
    if (!e) return;
    e->ownership = 0;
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
            e->ownership = binding_ownership(reference);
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
    case LITERAL:
        if (e->token.kind == TEMPLATE) {
            Function *start = resolve_template_operation(e->token, "start");
            Function *finish = resolve_template_operation(e->token, "finish");
            if (meo_context->effect_discovery) {
                sema_effects_native(start);
                sema_effects_native(finish);
            }
            if (e->template_literal) {
                Function *literal = resolve_template_operation(e->token, "literal");
                if (meo_context->effect_discovery) sema_effects_native(literal);
            }
            for (Expression *a = e->arguments; a; a = a->next) {
                a->template_formatter = NULL;
                discover_value(a, INVALID, NULL);
                Type storage = expression_value_type(a);
                Type type = base_value_type(storage);
                require_template_value(a, type);
                if (is_null_literal(a) || has_nullable_storage(storage) ||
                    has_nullable_storage(expression_storage_type(a))) {
                    Function *null = resolve_template_operation(a->token, "null");
                    if (meo_context->effect_discovery) sema_effects_native(null);
                }
                if (is_null_literal(a)) continue;
                if (a->kind == LITERAL && a->token.kind == STRING) {
                    if (strlen(a->token.text) > 2) {
                        Function *literal = resolve_template_operation(a->token, "literal");
                        if (meo_context->effect_discovery) sema_effects_native(literal);
                    }
                    continue;
                }
                if (type == TEXT) {
                    a->template_formatter = resolve_template_operation(a->token, "text");
                } else {
                    Token formatter = a->token;
                    formatter.text = "toString";
                    a->template_formatter = compiler_default_binding(type, formatter);
                    if (!a->template_formatter) fail("missing scalar formatter for %s", type_name(type));
                }
                if (meo_context->effect_discovery) sema_effects_native(a->template_formatter);
            }
            return;
        }
        break;
    case LAMBDA: {
        callable = struct_for_type(expected);
        if (e->lambda->task_body && weak && weak->task_result)
            analyze_task_closure(require_task_initializer(e, weak), weak->task_result);
        else if (expected && !weak) {
            callable = require_closure_context(e, expected);
            analyze_closure(e->lambda, callable);
        }
        if (meo_context->effect_discovery) {
            if (e->lambda->task_body && weak && weak->task_result)
                sema_effects_task(e->lambda);
            sema_effects_enter_function_scope(e->lambda);
        }
        if (meo_context->current_class)
            check_method_records(e->lambda);
        SemanticScope scope = enter_lambda_scope(e->lambda);
        FlowRoutes routes;
        if (callable && callable->callable_type)
            routes = discover_block(e->lambda->body, (ReturnTarget){callable->callable_result, callable->callable_result_class, NULL});
        else
            routes = discover_block(e->lambda->body, (ReturnTarget){weak ? weak->task_result : INVALID, NULL, NULL});
        /* Typed callable/task bodies have the same total-return contract as
           named functions. An unresolved contextual literal remains pending. */
        if (e->lambda->closure_signature)
            require_function_exit(e->lambda, routes & FLOW_NEXT);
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
        require_callable_local(local);
        Token name = e->left && e->left->kind == VARIABLE ? e->left->token : e->token;
        StructType *structure = find_struct(name);
        if (structure) {
            if (meo_context->current_class)
                check_class_record(structure->type, LIST_NONE, name);
            require_constructible(structure);
            require_positional_arguments(e);
            Binding *field = structure->fields;
            for (Expression *arg = e->arguments; arg; arg = arg->next) {
                require_field_argument(structure, field, arg);
                discover_value(arg, field ? field->type : INVALID, field ? field->class_type : NULL);
                if (field)
                    field = field->next;
            }
            require_field_argument(structure, field, NULL);
            return;
        }
        target = local ? find_function_call(e) : resolve_call_target(e, NULL, expected, weak, 1);
        target = require_function_target(e, target);
        break;
    }
    case INDEX:
        discover_index(e, NULL);
        return;
    case METHOD:
        if (indexed_stream_map(e)) {
            discover(e->left->left, INVALID, NULL);
            discover_value(e->left->right, INTEGER, NULL);
            BuiltinMethod method = resolve_builtin_method(e, indexed_stream_map(e));
            require_ready_buffer(e->arguments, method.ready->name, method.writes_buffer);
            discover(e->arguments, INVALID, NULL);
            for (Expression *a = e->arguments->next; a; a = a->next)
                discover_value(a, INTEGER, NULL);
            if (meo_context->effect_discovery) sema_effects_suspension(e->token.text);
            flow_invalidate_receiver();
            return;
        }
        discover(e->left, INVALID, NULL);
        {
            Binding *channel = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
            if (!channel && e->left->kind == VARIABLE) {
                StructType *type = find_struct(e->left->token);
                Function *user = type && type->enum_type ? resolve_enum_static_method(e, type) : NULL;
                if (type && type->enum_type && !user)
                    require_enum_static_intrinsic(e, type);
                Type input = type && type->enum_type && !user ? enum_integer_input(e) : INVALID;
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
                locate(e->token);
                require_enum_intrinsic(e, receiver_layout);
                for (Expression *arg = e->arguments; arg; arg = arg->next)
                    discover_value(arg, receiver_layout->type, NULL);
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
                    locate(arg->token);
                    Binding *input = arg->kind == VARIABLE ? find_local(arg->token.text) : NULL;
                    if (input) require_value_binding(input);
                    discover_value(arg, message, NULL);
                }
                flow_invalidate_receiver();
                return;
            }
        }
        if (equal(e->token.text, "create") && e->left->kind == FIELD) {
            Binding *field = resolve_field(e->left);
            if (field->callable_signature) {
                require_embedded_callable_create(e, field);
                discover(e->arguments, field->callable_signature->type, NULL);
                return;
            }
        }
        locate(e->token);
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
        require_field_receiver(e->left);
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
        Binding *result_field = e->static_access ? e->static_access :
            base ? find_field(base, e->token.text) : NULL;
        e->ownership = binding_ownership(result_field);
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
            if (!target && !owner->channel_message && !owner->task_result)
                require_default_constructor(e->arguments);
        } else if (e->list_type) {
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
    case CAST:
    case TYPE_TEST: {
        Class *target_class = require_class(e->token);
        /* A cast changes the visible class, never the source lifetime.
           Field discovery uses this class to identify embedded children. */
        if (e->kind == CAST) e->lifetime_class = target_class;
        discover(e->left, INVALID, NULL);
        Binding *source = checked_type_operand(e);
        if (source && e->kind == CAST) check_weak_input(e->left, source->class_type);
        return;
    }
    case LOGICAL_NOT:
        discover(e->left, BOOL, NULL);
        check_operand(e->left, BOOL);
        return;
    case NEGATE: {
        discover(e->left, expected, NULL);
        check_operand(e->left, INVALID);
        Type input = expression_value_type(e->left);
        if (input) {
            locate(e->token);
            if (equal(e->token.text, "~")) require_flags(input, e->token.text);
            else require_arithmetic(input, e->token.text, 0);
        }
        return;
    }
    case AWAIT:
        if (meo_context->effect_discovery) sema_effects_suspension("await");
        discover(e->left, INVALID, NULL);
        locate(e->token);
        require_await_target(e->left);
        if (meo_context->effect_discovery) flow_invalidate_receiver();
        return;
    case BINARY:
        discover_binary(e, expected);
        return;
    case TRANSFER: {
        require_transfer_context(e);
        Expression *previous = meo_context->resource_result_use;
        meo_context->resource_result_use = e->left;
        discover(e->left, INVALID, NULL);
        meo_context->resource_result_use = previous;
        break;
    }
    default:
        discover(e->left, e->kind == NEGATE ? expected : INVALID, NULL);
        discover(e->right, INTEGER, NULL);
        break;
    }
    /* Also catch temporaries, such as readRow().v_id, with no record local. */
    if (e->kind == CALL || e->kind == METHOD)
        e->lifetime_class = callable ? callable->callable_result_class : weak_result_class(target);
    if (e->kind == CALL || e->kind == METHOD)
        require_resource_result_use(target, meo_context->resource_result_use == e);
    if (meo_context->current_class && (target || callable))
        check_class_record(target ? target->type : callable->callable_result, LIST_NONE, e->token);
    if (meo_context->effect_discovery) {
        if (e->kind == CALL) {
            if (callable) {
                sema_effects_callable(e, callable);
            } else if (target) {
                CallArgument *bound = bind_effect_arguments(e->arguments, target);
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
                CallArgument *bound = bind_effect_arguments(e->arguments, target);
                sema_effects_call(e, target, bound);
            }
        } else if (e->kind == NEW_OBJECT && target) {
            CallArgument *bound = bind_effect_arguments(e->arguments, target);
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
    Expression *authorized = e->kind == NEW_OBJECT && e->runtime_type == RT_NATIVE_RESOURCE ? e->arguments : NULL;
    Expression *previous_transfer = set_transfer_context(authorized);
    discover_arguments(e->arguments, target, callable);
    set_transfer_context(previous_transfer);
    if (flow_receiver_boundary(e)) flow_invalidate_receiver();
}


static FlowRoutes discover_sequence(Statement *body, ReturnTarget returns) {
    FlowRoutes routes = FLOW_NEXT;
    Binding *outer = meo_context->locals;
    for (Statement *s = body; s; s = s->next) {
        FlowRoutes nested = FLOW_NEXT;
        locate(s->token);
        if (meo_context->effect_discovery) sema_effects_set_statement(s);
        if (s->kind == INVOKE) require_invocation(s->value);
        if (s->kind == INVOKE && builtin_yield(s->value)) {
            if (meo_context->effect_discovery) {
                sema_effects_suspension("yield");
                flow_invalidate_receiver();
            }
            if (s->value->arguments) discover_value(s->value->arguments, INTEGER, NULL);
            routes = flow_append(routes, s->kind, nested);
            continue;
        }
        switch (s->kind) {
        case DECLARE:
        case OWN:
        case OBSERVE: {
            Class *owner = NULL;
            Type type = declaration_type(s, &owner);
            require_local_initializer(s, type);
            if (meo_context->current_class)
                check_class_record(type, s->list_type, s->token);
            Class *actual = owner;
            if (s->kind == OWN && s->constructor.text && !s->copy_constructor &&
                !(struct_for_type(type) && struct_for_type(type)->callable_type) &&
                s->runtime_type != RT_NATIVE_VIEW && s->runtime_type != RT_NATIVE_RESOURCE &&
                s->runtime_type != RT_NATIVE_CALLBACK && !ready_owner(s->runtime_type))
                actual = require_constructor_identity(s);
            if (s->kind == OWN && owner && s->constructor.text) {
                if (!s->list_type && !s->runtime_type) {
                    actual = require_class(s->constructor);
                    require_concrete(actual);
                    if (!s->copy_constructor && !is_subclass(actual, owner))
                        fail("constructor must match class '%s'", owner->name.text);
                }
                semantic_observe(MEO_SEMANTIC_CLASS_REFERENCE, &s->constructor,
                                 INVALID, actual, NULL);
            }
            if (meo_context->effect_discovery && s->kind == OWN && owner && !s->list_type) {
                s->resource_class = actual;
                /* A source proof, shared by check and emission. Prove field
                   stability before relying on a newly allocated closed slot. */
                s->owner_exposed = 1;
                if (actual == owner && !owner->constructor && !owner->base) s->local_class = owner;
            }
            if (s->kind == OBSERVE && s->list_type &&
                s->value && s->value->kind == VARIABLE)
                checked_reference_source(s->value, owner, s->list_type);
            ReadyOp *factory_op = NULL;
            if (s->kind == OWN && ready_owner(s->runtime_type)) {
                ReadyOp *op = discover_ready_factory(s);
                if (ready_waits(op) && meo_context->effect_discovery)
                    sema_effects_suspension(op->name);
                if (s->value->kind == CALL) factory_op = op;
            }
            if (meo_context->effect_discovery && s->kind == OBSERVE)
                expose_weak_source(s->value, NULL);
            Binding *view_source = NULL;
            if (s->kind == OWN && (s->runtime_type == RT_NATIVE_BUFFER ||
                                  s->runtime_type == RT_NATIVE_VIEW)) {
                require_native_constructor(s);
                Expression *number = s->value->arguments;
                if (s->runtime_type == RT_NATIVE_VIEW) number = number->next;
                for (; number; number = number->next) discover_value(number, INTEGER, NULL);
            }
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_VIEW && s->value &&
                s->value->arguments && s->value->arguments->kind == VARIABLE) {
                view_source = find_local(s->value->arguments->token.text);
            }
            Function *callback_stop = NULL;
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_CALLBACK && s->value) {
                require_callback_constructor(s);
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
                CallbackTargets targets = checked_callback_targets(s);
                callback_stop = targets.stop;
                if (meo_context->effect_discovery) {
                    sema_effects_native(targets.start);
                    sema_effects_native(targets.stop);
                }
            }
            if (s->copy_constructor) {
                class_copy_source(s, owner);
                if (s->copy_fallback) discover(s->copy_fallback, OBJECT, owner);
            } else if (s->kind == OWN && owner && owner->channel_message && !s->list_type) {
                Expression *limits = s->value->arguments;
                require_channel_limits(limits);
                discover_value(limits, INTEGER, NULL);
                discover_value(limits->next, INTEGER, NULL);
            } else if (!factory_op && s->kind == OWN && s->constructor.text) {
                Function *ctor = actual && !s->list_type ? class_constructor(actual, s->value->arguments) : NULL;
                if (!ctor && !s->runtime_type &&
                    !(owner && (owner->channel_message || owner->task_result)))
                    require_default_constructor(s->value->arguments);
                if (meo_context->effect_discovery && ctor) {
                    CallArgument *bound = bind_effect_arguments(s->value->arguments, ctor);
                    sema_effects_constructor_call(s->value, ctor, bound);
                }
                Expression *previous_transfer = set_transfer_context(
                    s->runtime_type == RT_NATIVE_RESOURCE ? s->value->arguments : NULL);
                discover_arguments(s->value->arguments, ctor, NULL);
                set_transfer_context(previous_transfer);
            } else if (s->kind == DECLARE)
                discover_value(s->value, type, owner);
            else if (!factory_op)
                discover(s->value, type, owner);
            if (s->kind != OWN) require_callable_store(s->value);
            if (s->kind == OBSERVE && !s->list_type && !s->runtime_type)
                check_weak_input(s->value, owner);
            Function *release = NULL;
            if (s->kind == OWN && s->runtime_type == RT_NATIVE_RESOURCE && s->value && s->value->arguments) {
                Expression *factory = s->value->arguments;
                if (factory->kind != TRANSFER) {
                    Function *opener;
                    release = resolve_resource_factory(s, &opener);
                    if (meo_context->effect_discovery && opener) sema_effects_native(opener);
                } else {
                    release = transfer_release(factory->left,
                        "NativeResource move requires transfer of a strong NativeResource local");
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
            require_exception_value(s->value, s->token);
            break;
        }
        case RETURN:
            require_return_shape(s->value, returns.type, returns.release);
            if (returns.release) discover_transfer_value(s->value, returns.type, returns.referent);
            else discover_value(s->value, returns.type, returns.referent);
            validate_return_ownership(s->value);
            if (returns.type == WEAK) check_weak_input(s->value, returns.referent);
            check_local_return(s->value, returns.type);
            break;
        case ASSIGN: {
            Expression *dest = s->destination;
            if (dest->kind == INDEX && s->assign_if_absent)
                require_conditional_target(NULL);
            if (dest->kind == INDEX) {
                discover_index(dest, s);
                break;
            }
            discover(dest, INVALID, NULL);
            if (dest->final_read) fail("cannot assign to module final");
            Binding *binding = checked_assignment_target(s);
            if (binding && binding->native_resource_contract.text && s->value->kind == NEW_OBJECT &&
                s->value->runtime_type == RT_NATIVE_RESOURCE) {
                Function *opener = resolve_resource_field_factory(s->value, binding);
                if (meo_context->effect_discovery) {
                    sema_effects_native(opener);
                    sema_effects_native(binding->native_resource_release);
                }
            }
            if (binding->runtime_type == RT_NATIVE_RESOURCE)
                discover_transfer_value(s->value, binding->type, binding->class_type);
            else discover_value(s->value, binding->type, binding->class_type);
            if (binding->callable_signature && binding->type == EMBEDDED && !is_null_literal(s->value)) {
                locate(dest->token);
                fail("embedded callable assignment requires create with a closure literal");
            }
            require_callable_store(s->value);
            if (binding->type == WEAK && !binding->list_type && !binding->runtime_type)
                check_weak_input(s->value, binding->class_type);
            if (s->value->kind == TRANSFER && binding &&
                (resource_owner(binding) || binding->native_resource_contract.text))
                check_resource_assignment(dest, binding, s->value->left);
            if (binding->type == EMBEDDED && !binding->runtime_type &&
                !binding->callable_signature && (binding->class_type || binding->list_type)) {
                /* Generic substitution can leave the diagnostic cursor on
                   the concrete type declaration. Report the write site. */
                locate(dest->token);
                check_embedded_field(binding, s->value);
            }
            if (binding && binding->type == EMBEDDED) {
                if (meo_context->effect_discovery && !binding->runtime_type)
                    sema_effects_destroy(binding->class_type, binding->list_type, 0);
                flow_invalidate_receiver();
            }
            if (meo_context->effect_discovery && binding && binding->type == WEAK)
                expose_weak_source(s->value, NULL);
            flow_stored(s);
            break;
        }
        case WHILE: case FOR_IN: {
            if (s->kind == FOR_IN) {
                discover(s->value, INVALID, NULL);
                resolve_iteration(s, &meo_context->next_iteration_id);
                if (s->kind == BLOCK) {
                    nested = discover_sequence(s->body, returns);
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
            discover_block(s->body, returns);
            flow_pop_locals(before);
            nested = flow_finish_control(plan);
            break;
        }
        case SUPER:
            require_super_position(meo_context->semantic_function, s);
            if (meo_context->effect_discovery && meo_context->current_class &&
                meo_context->current_class->base && meo_context->current_class->base->constructor) {
                Function *base_ctor = class_constructor(meo_context->current_class->base, s->value->arguments);
                CallArgument *bound = bind_effect_arguments(s->value->arguments, base_ctor);
                sema_effects_call(NULL, base_ctor, bound);
            }
            discover_arguments(s->value->arguments, meo_context->current_class && meo_context->current_class->base ?
                      class_constructor(meo_context->current_class->base, s->value->arguments) : NULL, NULL);
            break;
        case IF: {
            discover(s->value, BOOL, NULL);
            check_operand(s->value, BOOL);
            FlowBranch branch = flow_begin_if(s->value);
            FlowRoutes yes = discover_sequence(s->body, returns);
            flow_begin_else(&branch);
            FlowRoutes no = discover_sequence(s->alternative, returns);
            nested = flow_end_if(branch, yes, no);
            break;
        }
        case BLOCK:
            if (meo_context->effect_discovery && s->atomic_block) sema_effects_enter_atomic();
            nested = discover_sequence(s->body, returns);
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
                FlowRoutes exits = discover_sequence(arm->body, returns);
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
            discover_sequence(s->body, returns);
            flow_restore(entry);
            meo_context->current_this_live = live;
            FlowPlan plan = flow_plan_control(s);
            for (CatchClause *c = s->catches; c; c = c->next) {
                flow_enter_handler(plan, c);
                Binding *before = meo_context->locals;
                bind_catch(c);
                discover_sequence(c->body, returns);
                flow_pop_locals(before);
            }
            flow_enter_region(plan.cleanup);
            if (meo_context->effect_discovery) sema_effects_enter_finally();
            discover_sequence(s->finally_body, returns);
            if (meo_context->effect_discovery) sema_effects_leave_finally();
            nested = flow_finish_control(plan);
            break;
        }
        default:
            discover(s->value, INVALID, NULL);
            if (s->body) discover_block(s->body, returns);
            break;
        }
        routes = flow_append(routes, s->kind, nested);
    }
    flow_pop_locals(outer);
    return routes;
}

static FlowRoutes discover_block(Statement *body, ReturnTarget returns) {
    FlowState entry = flow_snapshot();
    FlowRoutes routes = discover_sequence(body, returns);
    flow_end_scope(entry);
    return routes;
}

static void visit_function(Function *function) {
    if (!function || function->generic_template || function->abstract_method || function->external)
        return;
    if (function->generic_origin)
        validate_parameters(function);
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
        require_implicit_super(function);
        Function *base = class_constructor(function->owner->base, NULL);
        if (base && !base->parameters) sema_effects_call(NULL, base, NULL);
    }
    if (class_initializer(function)) prepare_final_fields(function);
    FlowRoutes routes = discover_block(function->body, (ReturnTarget){function->type, function->result_class, function->result_release});
    if (class_initializer(function))
        verify_final_fields(function->owner->fields, function);
    require_function_exit(function, routes & FLOW_NEXT);
    if (meo_context->effect_discovery) sema_effects_end_function();
    meo_context->semantic_function = previous_function;
    set_specialization_context(previous);
}

/* Both consumers must revisit a body if a late dispatch target invalidated
   a cursor proof. Keep effect edges and editor notifications single-shot. */
static void recheck_cursor_proofs(void) {
    CursorProof *p = meo_context->cursor_proofs;
    if (!p) return;
    meo_context->cursor_proofs = NULL;
    SemanticObserver *observer = meo_context->semantic_observer;
    meo_context->semantic_observer = NULL;
    meo_context->effect_discovery = 0;
    while (p) {
        Function *fn = p->function;
        int invalidated = 0;
        do {
            if (!cursor_allocation_only(p->cursor)) invalidated = 1;
            p = p->next;
        } while (p && p->function == fn);
        if (invalidated) visit_function(fn);
    }
    meo_context->effect_discovery = 1;
    meo_context->semantic_observer = observer;
    reset_bindings();
    meo_context->current_class = NULL;
    meo_context->current_struct = NULL;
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
    recheck_cursor_proofs();
}
