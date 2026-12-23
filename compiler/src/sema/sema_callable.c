#include "sema_internal.h"
#include <string.h>

int task_result_supported(StructType *structure, int isolate) {
    if (!structure)
        return 1;
    if (structure->exception_type || structure->native_opaque || structure->callable_type ||
        structure->endpoint_message || (isolate && structure->native_struct))
        return 0;
    for (Binding *field = structure->fields; field; field = field->next)
        if (field->type == EMBEDDED || field->type == WEAK || is_native_pointer(field->type) ||
            !task_result_supported(struct_for_type(base_value_type(field->type)), isolate))
            return 0;
    return 1;
}

typedef struct ClosureName {
    const char *text;
    struct ClosureName *next;
} ClosureName;

static int closure_name_contains(ClosureName *names, const char *text) {
    for (; names; names = names->next)
        if (equal(names->text, text))
            return 1;
    return 0;
}

static void closure_name_add(ClosureName **names, const char *text) {
    if (closure_name_contains(*names, text))
        return;
    ClosureName *name = allocate(sizeof(*name));
    name->text = text;
    name->next = *names;
    *names = name;
}

static void collect_closure_declarations(Statement *statement, ClosureName **names);
static void collect_closure_pattern_declarations(SwitchPattern *pattern,
                                                 ClosureName **names);
static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names);

static void collect_closure_expression_declarations(Expression *expression,
                                                     ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA) {
        collect_closure_expression_declarations(expression->next, names);
        return;
    }
    collect_closure_expression_declarations(expression->left, names);
    collect_closure_expression_declarations(expression->right, names);
    collect_closure_expression_declarations(expression->arguments, names);
    collect_closure_expression_declarations(expression->next, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        collect_closure_pattern_declarations(arm->pattern, names);
        if (arm->pattern && arm->pattern->constant)
            collect_closure_expression_declarations(arm->pattern->constant, names);
        collect_closure_expression_declarations(arm->result, names);
        collect_closure_declarations(arm->body, names);
    }
}

static void collect_closure_pattern_declarations(SwitchPattern *pattern,
                                                 ClosureName **names) {
    if (!pattern)
        return;
    if (pattern->binding.text && pattern->binding.text[0])
        closure_name_add(names, pattern->binding.text);
    for (SwitchBinding *binding = pattern->bindings; binding; binding = binding->next)
        if (binding->nested)
            collect_closure_pattern_declarations(binding->nested, names);
        else if (strcmp(binding->name.text, "_"))
            closure_name_add(names, binding->name.text);
}

static void collect_closure_declarations(Statement *statement, ClosureName **names) {
    for (; statement; statement = statement->next) {
        if (statement->kind == DECLARE || statement->kind == OWN ||
            statement->kind == OBSERVE)
            closure_name_add(names, statement->token.text);
        if (statement->kind == FOR_IN) {
            closure_name_add(names, statement->token.text);
            if (statement->iteration_value.text)
                closure_name_add(names, statement->iteration_value.text);
        }
        collect_closure_expression_declarations(statement->value, names);
        collect_closure_expression_declarations(statement->destination, names);
        collect_closure_declarations(statement->body, names);
        collect_closure_declarations(statement->alternative, names);
        collect_closure_declarations(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            collect_closure_pattern_declarations(arm->pattern, names);
            collect_closure_expression_declarations(arm->result, names);
            collect_closure_declarations(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next) {
            if (clause->binding.text)
                closure_name_add(names, clause->binding.text);
            collect_closure_declarations(clause->body, names);
        }
    }
}

static void collect_closure_references(Expression *expression, ClosureName **names) {
    if (!expression)
        return;
    if (expression->kind == LAMBDA) {
        ClosureName *declared = NULL, *references = NULL;
        Function *lambda = expression->lambda;
        for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
            closure_name_add(&declared, parameter->name);
        collect_closure_declarations(lambda->body, &declared);
        collect_closure_statement_references(lambda->body, &references);
        for (ClosureName *reference = references; reference; reference = reference->next)
            if (!closure_name_contains(declared, reference->text))
                closure_name_add(names, reference->text);
    } else if (expression->kind == VARIABLE) {
        closure_name_add(names, expression->token.text);
    }
    if (expression->kind != LAMBDA) {
        collect_closure_references(expression->left, names);
        collect_closure_references(expression->right, names);
        collect_closure_references(expression->arguments, names);
    }
    collect_closure_references(expression->next, names);
    for (SwitchArm *arm = expression->switch_arms; arm; arm = arm->next) {
        if (arm->pattern)
            collect_closure_references(arm->pattern->constant, names);
        collect_closure_references(arm->result, names);
        collect_closure_statement_references(arm->body, names);
    }
}

static void collect_closure_statement_references(Statement *statement,
                                                 ClosureName **names) {
    for (; statement; statement = statement->next) {
        collect_closure_references(statement->value, names);
        collect_closure_references(statement->destination, names);
        collect_closure_statement_references(statement->body, names);
        collect_closure_statement_references(statement->alternative, names);
        collect_closure_statement_references(statement->finally_body, names);
        for (SwitchArm *arm = statement->switch_arms; arm; arm = arm->next) {
            if (arm->pattern)
                collect_closure_references(arm->pattern->constant, names);
            collect_closure_references(arm->result, names);
            collect_closure_statement_references(arm->body, names);
        }
        for (CatchClause *clause = statement->catches; clause; clause = clause->next)
            collect_closure_statement_references(clause->body, names);
    }
}

int isolate_value(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return type != WEAK && type != OBJECT && type != EMBEDDED && !is_native_pointer(type) &&
           (!structure || (!structure->managed && task_result_supported(structure, 1)));
}

static Binding *closure_captures(Function *lambda) {
    ClosureName *declared = NULL, *references = NULL;
    for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
        closure_name_add(&declared, parameter->name);
    collect_closure_declarations(lambda->body, &declared);
    collect_closure_statement_references(lambda->body, &references);
    Binding *captures = NULL;
    Binding **tail = &captures;
    for (Binding *local = vo4_context->locals; local; local = local->next) {
        if (!closure_name_contains(references, local->name) ||
            closure_name_contains(declared, local->name))
            continue;
        StructType *captured = struct_for_type(local->type);
        if (lambda->isolate_body && !(captured && captured->endpoint_message) &&
            (!isolate_value(local->type) || local->exception_value))
            fail("isolate capture '%s' must be a plain value or string", local->name);
        if (local->buffer_mode) fail(local->list_type ? "cannot capture a scoped List" : "cannot capture a scoped NativeBuffer");
        if (resource_borrowed(local)) fail("cannot capture a weak resource parameter");
        if (local->type == OBJECT)
            fail("closure cannot capture strong owner '%s'; capture a weak reference",
                 local->name);
        if (local->type == EMBEDDED)
            fail("closure cannot capture embedded object '%s'; capture a weak reference",
                 local->name);
        require_value_binding(local);
        if (is_native_pointer(local->type))
            fail("closure cannot capture native pointer '%s'", local->name);
        if (lambda->task_body && local->exception_value)
            fail("async cannot capture an exception; copy its fields first");
        Binding *capture = allocate(sizeof(*capture));
        /* Preserve the declared contract, including native restrictions.
           A capture has its own identity, no owner link or flow proofs. */
        *capture = *local;
        capture->id = capture;
        capture->other_views = NULL;
        capture->local_owner = NULL;
        capture->next = NULL;
        capture->next_declared = NULL;
        capture->declaring_class = NULL;
        capture->static_member = 0;
        capture->closure_owner = 0;
        *tail = capture;
        tail = &capture->next;
    }
    return captures;
}

void analyze_closure(Function *lambda, StructType *callable) {
    if (lambda->closure_signature) {
        if (lambda->closure_signature != callable)
            fail("closure literal is used with incompatible callable signatures");
        return;
    }
    CallableParameter *expected = callable->callable_parameters;
    Binding *parameter = lambda->parameters;
    for (; expected && parameter; expected = expected->next, parameter = parameter->next) {
        if (parameter->named_parameter)
            fail("closure parameters cannot be named");
        if (parameter->type == WEAK && !parameter->class_type) {
            parameter->class_type = reference_class(parameter->class_name, LIST_NONE);
            require_visible(parameter->class_name, parameter->class_type->exported);
        }
        if (parameter->type != expected->type ||
            (parameter->type == WEAK && parameter->class_type != expected->class_type))
            fail("closure parameter does not match callable '%s'", callable->name.text);
    }
    if (expected || parameter)
        fail("closure parameter count does not match callable '%s'", callable->name.text);
    lambda->type = callable->callable_result;
    lambda->result_class = callable->callable_result_class;
    lambda->closure_signature = callable;
    lambda->captures = closure_captures(lambda);
}

/* Discovery and lowering must see the same task-local capture slots. */
StructType *analyze_task_closure(Function *body, Type result) {
    StructType *signature = body->closure_signature;
    if (!signature) {
        signature = allocate(sizeof(*signature));
        signature->callable_result = result;
    }
    if (signature->callable_result != result)
        fail("incompatible async result type");
    analyze_closure(body, signature);
    return signature;
}

StructType *callable_receiver(Expression *e, Binding **local) {
    *local = e->left && e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
    StructType *type = struct_for_type(*local ? (*local)->type : e->left ? hint(e->left) : INVALID);
    return type && type->callable_type ? type : NULL;
}

static int callable_matches_function(StructType *callable, Function *function) {
    if (callable->callable_result != function->type ||
        (function->type == WEAK && callable->callable_result_class != function->result_class))
        return 0;
    CallableParameter *signature = callable->callable_parameters;
    Binding *parameter = function->parameters;
    for (; signature && parameter; signature = signature->next, parameter = parameter->next) {
        if (parameter->named_parameter || parameter->resource_mode || signature->type != parameter->type)
            return 0;
        if (signature->type == WEAK && signature->class_type != parameter->class_type)
            return 0;
    }
    return !signature && !parameter;
}

/* Declaration validation guarantees a unique ordinary function per arity. */
static Function *ordinary_reference(Token name, StructType *callable) {
    unsigned arity = 0;
    for (CallableParameter *p = callable->callable_parameters; p; p = p->next)
        ++arity;
    Function *match = find_function_with_arity(name, arity);
    if (match) {
        require_visible(name, match->exported);
        if (match->external)
            fail("external function '%s' cannot be used as a callable value", name.text);
    }
    return match;
}

/* Ordinary overloads are selected by arity. Only an explicit tuple
   bypasses an ordinary declaration of the same arity. */
Function *resolve_callable_reference(Expression *expression, StructType *callable, Binding **receiver) {
    Token name = expression->token;
    Function *target = expression->callable_target;
    int method = expression->kind == FIELD;
    if (method) {
        /* Bindings belong to the current scope. Cache only the function. */
        Binding *ignored = NULL;
        Function *declaration = resolve_bound_method(expression, receiver ? receiver : &ignored);
        if (!declaration)
            return NULL;
        if (!target)
            target = declaration->generic_template ?
                     specialize_reference(expression, declaration, callable) : declaration;
    } else if (!target) {
        if (!expression->type_arguments)
            target = ordinary_reference(name, callable);
        if (!target && generic_signature(name))
            target = specialize_reference(expression, NULL, callable);
    }
    if (!target || !callable_matches_function(callable, target)) {
        locate(name);
        fail("%s '%s' does not match callable '%s'", method ? "method" : "function",
             name.text, callable->name.text);
    }
    return expression->callable_target = target;
}
