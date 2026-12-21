#include "sema_internal.h"

typedef struct InterfaceImplementation {
    Function *method;
    Class *class_type;
    struct InterfaceImplementation *next;
} InterfaceImplementation;

Function *interface_implementation(Function *root, Class *class_type) {
    for (InterfaceImplementation *entry = root->implementations; entry; entry = entry->next)
        if (entry->class_type == class_type)
            return entry->method;
    return NULL;
}

Function *resolved_specialization(Expression *call, Function *method) {
    if (!call->specialization || call->specialization->generic_origin != method)
        fail("internal error: unresolved generic method '%s'", call->token.text);
    return call->specialization;
}

void validate_specializations(void) {
    specialize_functions();
    validate_late_generic_structs();
    validate_specialization_types();
    validate_late_generic_classes();
}

static int prepare_dispatches(void) {
    int added = 0;
    for (Function *root = functions; root; root = root->next) {
        if (!root->abstract_method || !root->generic_origin || !root->owner ||
            !root->owner->interface_type)
            continue;
        for (Class *class_type = classes; class_type; class_type = class_type->next) {
            if (class_type->interface_type || class_type->abstract_class ||
                !implements_interface(class_type, root->owner) ||
                interface_implementation(root, class_type))
                continue;
            Function *template = find_method(class_type, root->name.text);
            if (!template || !template->generic_template) {
                locate(root->name);
                fail("missing generic implementation of interface method '%s'", root->name.text);
            }
            Expression call = {0};
            call.token = root->name;
            Specialization *previous = set_specialization_context(root->generic_instance);
            Function *method = specialize_method_call(&call, template, root->generic_instance->arguments);
            set_specialization_context(previous);
            validate_specializations();
            if (!same_function_signature(root, method)) {
                locate(root->name);
                fail("specialization of '%s' must match its interface signature", root->name.text);
            }
            InterfaceImplementation *entry = allocate(sizeof(*entry));
            *entry = (InterfaceImplementation){method, class_type, root->implementations};
            root->implementations = entry;
            added = 1;
        }
    }
    return added;
}

/* Inspect only bodies containing generic calls or method references. This
   keeps unrelated native operations and ownership checks on their normal path. */
static int needs_block(Statement *body);

static int needs_expression(Expression *e) {
    if (!e)
        return 0;
    if ((e->kind == VARIABLE && (e->type_arguments || generic_signature(e->token))) ||
        (e->kind == LAMBDA && !e->lambda->task_body) ||
        (e->kind == CALL && (e->specialization || (e->left && e->left->specialization) ||
                             generic_signature(e->token) || generic_struct_export(e->token) >= 0)) ||
        (e->kind == NEW_OBJECT && !e->list_type && !e->token.generic_type &&
         generic_class_export(e->token) >= 0) ||
        ((e->kind == METHOD || e->kind == FIELD) && generic_method_named(e->token.text)))
        return 1;
    if (needs_expression(e->left) || needs_expression(e->right))
        return 1;
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (needs_expression(arg))
            return 1;
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
        if (needs_expression(arm->result) || needs_expression(arm->pattern->constant))
            return 1;
    return e->lambda && needs_block(e->lambda->body);
}

static int needs_block(Statement *body) {
    for (Statement *s = body; s; s = s->next) {
        if (needs_expression(s->value) || needs_expression(s->destination) ||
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

static void discover_block(Statement *body, Type result, Class *result_class);
static void discover(Expression *e, Type expected, Class *weak);

static void arguments(Expression *args, Function *target, StructType *callable) {
    if (!args)
        return;
    if (target && !target->external) {
        unsigned count = parameter_count(target);
        CallArgument *bound = bind_call_arguments(args, target, count);
        for (unsigned i = 0; i < count; ++i) {
            Binding *p = bound[i].parameter;
            if (p->resource_mode) {
                /* Transferred fields and call results acquire their final
                   binding during lowering. Check known owners here too. */
                Expression *input = bound[i].input;
                Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
                if (!local || local->list_type != LIST_NATIVE_RESOURCE || local->native_resource_release)
                    resource_argument_binding(bound, i);
            } else {
                discover(bound[i].input, p->type, p->class_type);
            }
        }
        return;
    }
    CallableParameter *parameter = callable ? callable->callable_parameters : NULL;
    for (Expression *arg = args; arg; arg = arg->next) {
        discover(arg, parameter ? parameter->type : INVALID, parameter ? parameter->class_type : NULL);
        if (parameter)
            parameter = parameter->next;
    }
}

static int builtin_arguments(Expression *e) {
    if (!e->arguments)
        return 0;
    Type receiver_type = hint(e->left);
    StructType *endpoint = struct_for_type(receiver_type);
    if (endpoint && endpoint->endpoint_message && endpoint->sender &&
        (equal(e->token.text, "send") || equal(e->token.text, "trySend"))) {
        discover(e->arguments, endpoint->endpoint_message->type, NULL);
        return 1;
    }
    if (receiver_type == TEXT) {
        const StringOperation *op = string_operation(e->token);
        if (!op)
            return 0;
        unsigned i = 0;
        for (Expression *a = e->arguments; a && i < 3; a = a->next, ++i)
            discover(a, op->parameters[i], NULL);
        return 1;
    }
    Binding *receiver = lookup_binding(e->left);
    int tag = receiver ? receiver->list_type : 0;
    if (!tag)
        return 0;
    CollectionShape shape = collection_shape(tag, receiver->class_type);
    if (!shape.count)
        return 0;
    const char *name = e->token.text;
    for (Expression *a = e->arguments; a; a = a->next) {
        if (tag > 0 && equal(name, "join"))
            discover(a, TEXT, NULL);
        else if (tag > 0 && a == e->arguments && (equal(name, "insertAt") || equal(name, "replaceAt") ||
                 equal(name, "removeAt") || equal(name, "reserve")))
            discover(a, INTEGER, NULL);
        else {
            CollectionMember member = shape.members[shape.count == 2 && a != e->arguments];
            discover(a, member.type, member.referent);
        }
    }
    return 1;
}

static void discover(Expression *e, Type expected, Class *weak) {
    if (!needs_expression(e)) {
        if (e && (e->kind == CALL || e->kind == METHOD))
            current_this_live = 0;
        return;
    }
    locate(e->token);
    Function *target = NULL;
    StructType *callable = NULL;
    switch (e->kind) {
    case VARIABLE:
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
        LambdaScope scope = enter_lambda_scope(e->lambda);
        if (callable && callable->callable_type)
            discover_block(e->lambda->body, callable->callable_result, callable->callable_result_class);
        else
            discover_block(e->lambda->body, weak ? weak->task_result : INVALID, NULL);
        leave_lambda_scope(scope);
        return;
    }
    case CALL: {
        Binding *local;
        if (e->left && e->left->kind != VARIABLE)
            discover(e->left, INVALID, NULL);
        callable = callable_receiver(e, &local);
        if (callable)
            break;
        Token name = e->left && e->left->kind == VARIABLE ? e->left->token : e->token;
        StructType *structure = find_struct(name);
        if (!structure && !local)
            structure = infer_struct_constructor(e, expected, 1);
        if (structure) {
            target = structure->constructor;
            if (!target) {
                Binding *field = structure->fields;
                for (Expression *arg = e->arguments; arg; arg = arg->next) {
                    discover(arg, field ? field->type : INVALID, field ? field->class_type : NULL);
                    if (field)
                        field = field->next;
                }
                return;
            }
            break;
        }
        target = local ? find_function_call(e) : resolve_call_target(e, NULL, expected, weak, 1);
        break;
    }
    case INDEX: {
        discover(e->left, INVALID, NULL);
        int tag = resolve_list_receiver(e)->list_type;
        MapType *map = tag < 0 ? map_type(tag) : NULL;
        discover(e->right, map ? map->key : INTEGER, map ? map->key_referent : NULL);
        return;
    }
    case METHOD:
        discover(e->left, INVALID, NULL);
        if (equal(e->token.text, "create") && e->left->kind == FIELD) {
            Binding *field = resolve_field(e->left);
            if (field->callable_signature) {
                discover(e->arguments, field->callable_signature->type, NULL);
                return;
            }
        }
        if (builtin_arguments(e)) {
            current_this_live = 0;
            return;
        }
        target = lookup_result_method(e);
        if (target)
            target = resolve_call_target(e, target, expected, weak, 1);
        break;
    case FIELD: {
        discover(e->left, INVALID, NULL);
        callable = struct_for_type(expected);
        if (callable && callable->callable_type)
            resolve_callable_reference(e, callable, NULL);
        return;
    }
    case NEW_OBJECT:
        if (weak && !e->list_type && !e->token.generic_type) {
            Token name;
            TypeArgument *args;
            if (generic_type_parts(OBJECT, weak, &name, &args) &&
                same_declaration_name(name, e->token))
                e->token = inferred_type_use(e->token, args);
        }
        if (!e->list_type)
            target = require_class(e->token)->constructor;
        break;
    case SWITCH_EXPRESSION:
        discover(e->left, INVALID, NULL);
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
            discover(arm->pattern->constant, hint(e->left), NULL);
            Binding *outer = locals;
            bind_switch_pattern(arm->pattern);
            discover(arm->result, expected, weak);
            locals = outer;
        }
        return;
    case BINARY: {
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
        discover(e->right, operand, NULL);
        return;
    }
    default:
        discover(e->left, e->kind == NEGATE ? expected : INVALID, NULL);
        discover(e->right, INTEGER, NULL);
        break;
    }
    arguments(e->arguments, target, callable);
    if (e->kind == CALL || e->kind == METHOD)
        current_this_live = 0;
}

static void discover_block(Statement *body, Type result, Class *result_class) {
    Binding *outer = locals;
    for (Statement *s = body; s; s = s->next) {
        locate(s->token);
        if (s->kind == WHILE || s->kind == FOR_IN || s->kind == TRY) {
            invalidate_assigned_smart_types(s->body);
            current_this_live = 0;
        }
        if (s->kind == TRY) {
            invalidate_assigned_smart_types(s->finally_body);
            for (CatchClause *c = s->catches; c; c = c->next)
                invalidate_assigned_smart_types(c->body);
        }
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            invalidate_assigned_smart_types(arm->body);
        switch (s->kind) {
        case DECLARE:
        case OWN:
        case OBSERVE: {
            Type type = s->type;
            Class *owner = NULL;
            if (s->kind == OBSERVE && s->class_name.generic_type && generic_struct_export(s->class_name) >= 0)
                type = find_struct(s->class_name)->type;
            if (!type) {
                type = s->kind == OBSERVE ? WEAK : OBJECT;
                owner = reference_class(s->class_name, s->list_type);
            }
            if (s->kind == OWN && s->constructor.text && needs_expression(s->value))
                arguments(s->value->arguments, owner && !s->list_type ? owner->constructor : NULL, NULL);
            else
                discover(s->value, type, owner);
            Function *release = NULL;
            if (s->kind == OWN && s->list_type == LIST_NATIVE_RESOURCE && s->value && s->value->arguments) {
                Expression *factory = s->value->arguments;
                if (factory->kind != TRANSFER) {
                    Function *opener;
                    release = resolve_resource_factory(s, &opener);
                } else if (factory->left->kind == VARIABLE) {
                    Binding *source = find_local(factory->left->token.text);
                    if (resource_borrowed(source))
                        fail("cannot transfer a weak resource parameter");
                    if (source)
                        release = source->native_resource_release;
                }
            }
            bind_token(&s->token, type);
            if (release)
                bind_resource_contract(locals, release);
            locals->class_type = owner;
            locals->list_type = s->list_type;
            locals->closure_owner = s->kind == OWN && type != OBJECT;
            break;
        }
        case RETURN:
            validate_return_ownership(s->value);
            discover(s->value, result, result_class);
            break;
        case ASSIGN: {
            Expression *dest = s->destination;
            discover(dest, INVALID, NULL);
            Binding *binding = dest->kind == VARIABLE ? find_local(dest->token.text) : NULL;
            if (needs_expression(s->value)) {
                if (dest->kind == FIELD)
                    binding = resolve_field(dest);
                if (dest->kind == INDEX) {
                    CollectionMember item = indexed_member(resolve_list_receiver(dest));
                    discover(s->value, item.type, item.referent);
                } else {
                    discover(s->value, binding ? binding->type : INVALID, binding ? binding->class_type : NULL);
                }
            }
            flow_assignment(dest);
            break;
        }
        case FOR_IN: {
            discover(s->value, INVALID, NULL);
            Binding *before = locals;
            bind_token(&s->token, s->type ? s->type : WEAK);
            if (!s->type) {
                locals->list_type = s->list_type;
                locals->class_type = reference_class(s->class_name, s->list_type);
            }
            if (s->iteration_value.text) {
                bind_token(&s->iteration_value, s->iteration_type ? s->iteration_type : WEAK);
                if (!s->iteration_type) {
                    locals->list_type = s->iteration_collection;
                    locals->class_type = reference_class(s->iteration_class, s->iteration_collection);
                }
            }
            discover_block(s->body, result, result_class);
            locals = before;
            break;
        }
        case SUPER:
            arguments(s->value->arguments, current_class && current_class->base ?
                      current_class->base->constructor : NULL, NULL);
            break;
        default: {
            discover(s->value, s->kind == IF || s->kind == WHILE ? BOOL : INVALID, NULL);
            FlowBranch branch;
            if (s->kind == IF)
                branch = flow_begin_if(s->value);
            int live = current_this_live;
            discover_block(s->body, result, result_class);
            if (s->kind == IF) {
                int then_live = current_this_live;
                flow_begin_else(&branch);
                current_this_live = live;
                discover_block(s->alternative, result, result_class);
                flow_end_if(branch);
                current_this_live = current_this_live && then_live;
            }
            for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next) {
                Binding *before = locals;
                discover(arm->pattern->constant, INVALID, NULL);
                bind_switch_pattern(arm->pattern);
                discover_block(arm->body, result, result_class);
                locals = before;
            }
            for (CatchClause *c = s->catches; c; c = c->next) {
                Binding *before = locals;
                if (c->binding.text) {
                    bind_token(&c->binding, intern_struct(c->type_name)->type);
                    locals->exception_value = 1;
                }
                discover_block(c->body, result, result_class);
                locals = before;
            }
            discover_block(s->finally_body, result, result_class);
            break;
        }
        }
    }
    locals = outer;
}

static void visit_function(Function *function) {
    if (!function || function->generic_template || function->abstract_method || function->external)
        return;
    if (function->generic_origin)
        validate_parameters(function);
    if (!function->generic_origin && !needs_block(function->body))
        return;
    reset_bindings();
    current_class = function->owner;
    current_struct = function->struct_owner;
    if (current_struct && !function->static_method)
        bind_receiver(function, current_struct->type);
    if (current_class && !function->static_method) {
        current_this_live = current_class->constructor != function;
        bind_receiver(function, current_this_live ? WEAK : OBJECT);
    }
    Specialization *previous = set_specialization_context(function->generic_instance ? function->generic_instance :
        current_class ? current_class->generic_instance : current_struct ? current_struct->generic_instance : NULL);
    bind_parameters(function);
    discover_block(function->body, function->type, function->result_class);
    set_specialization_context(previous);
}

void discover_specializations(void) {
    StructType **structure = &struct_layouts;
    Class **owner = &classes;
    Function **function = &functions;
    /* All three lists grow as bodies are specialized. Check dispatch again
       after visiting new classes, even if their interface roots are old. */
    for (;;) {
        if (*structure) {
            StructType *type = *structure;
            visit_function(type->constructor);
            for (Function *m = type->methods; m; m = m->next)
                visit_function(m);
            structure = &type->layout_next;
        } else if (*owner) {
            Class *type = *owner;
            current_class = type;
            current_struct = NULL;
            reset_bindings();
            Specialization *previous = set_specialization_context(type->generic_instance);
            for (Binding *field = type->static_fields; field; field = field->next)
                discover(field->initializer, field->type, field->class_type);
            set_specialization_context(previous);
            visit_function(type->constructor);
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
    current_class = NULL;
    current_struct = NULL;
}
