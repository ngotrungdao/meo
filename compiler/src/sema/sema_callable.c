#include "sema_internal.h"
#include <string.h>

typedef struct ClosureName {
    const char *text;
    const Token *use;
    struct ClosureName *next;
} ClosureName;

static ClosureName *closure_name_find(ClosureName *names, const char *text) {
    for (; names; names = names->next)
        if (equal(names->text, text))
            return names;
    return NULL;
}

static void closure_name_add(ClosureName **names, const char *text, const Token *use) {
    if (closure_name_find(*names, text))
        return;
    ClosureName *name = allocate(sizeof(*name));
    name->text = text;
    name->use = use;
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
        closure_name_add(names, pattern->binding.text, NULL);
}

static void collect_closure_declarations(Statement *statement, ClosureName **names) {
    for (; statement; statement = statement->next) {
        if (statement->kind == DECLARE || statement->kind == OWN ||
            statement->kind == OBSERVE)
            closure_name_add(names, statement->token.text, NULL);
        if (statement->kind == FOR_IN) {
            closure_name_add(names, statement->token.text, NULL);
            if (statement->iteration_value.text)
                closure_name_add(names, statement->iteration_value.text, NULL);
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
                closure_name_add(names, clause->binding.text, NULL);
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
            closure_name_add(&declared, parameter->name, NULL);
        collect_closure_declarations(lambda->body, &declared);
        collect_closure_statement_references(lambda->body, &references);
        for (ClosureName *reference = references; reference; reference = reference->next)
            if (!closure_name_find(declared, reference->text))
                closure_name_add(names, reference->text, reference->use);
    } else if (expression->kind == VARIABLE) {
        closure_name_add(names, expression->token.text, &expression->token);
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

static Binding *closure_captures(Function *lambda) {
    ClosureName *declared = NULL, *references = NULL;
    for (Binding *parameter = lambda->parameters; parameter; parameter = parameter->next)
        closure_name_add(&declared, parameter->name, NULL);
    collect_closure_declarations(lambda->body, &declared);
    collect_closure_statement_references(lambda->body, &references);
    Binding *captures = NULL;
    Binding **tail = &captures;
    for (Binding *local = meo_context->locals; local; local = local->next) {
        ClosureName *reference = closure_name_find(references, local->name);
        if (!reference || closure_name_find(declared, local->name))
            continue;
        require_capture(lambda, local, reference->use);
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
        capture->owned_here = 0;
        capture->captured_snapshot = 1;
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
        if (!same_signature_type(parameter->type, parameter->class_type, expected->type, expected->class_type))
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
Function *require_task_initializer(Expression *expression, Class *type) {
    if (type && type->isolate && (expression->kind != LAMBDA || !expression->lambda->isolate_body))
        fail("Isolate<T> requires an isolate initializer");
    if (!type || !type->task_result || expression->kind != LAMBDA || !expression->lambda->task_body)
        fail("Task<T> requires an async block and a strong or embedded owner");
    if (type->isolate != expression->lambda->isolate_body)
        fail("isolate and async initializers cannot be interchanged");
    return expression->lambda;
}

StructType *analyze_task_closure(Function *body, Type result) {
    require_task_result(result, body->isolate_body);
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

/* Arity and ownership roles are knowable before generic type inference.
   Resolved type identity remains mandatory after specialization. */
int callable_shape_matches(StructType *callable, Function *function) {
    if ((function->type == WEAK) != (callable->callable_result == WEAK)) return 0;
    CallableParameter *signature = callable->callable_parameters;
    Binding *parameter = function->parameters;
    for (; signature && parameter; signature = signature->next, parameter = parameter->next)
        if (parameter->named_parameter || parameter->resource_mode ||
            (parameter->type == WEAK) != (signature->type == WEAK)) return 0;
    return !signature && !parameter;
}

static int callable_matches_function(StructType *callable, Function *function) {
    if (!callable_shape_matches(callable, function)) return 0;
    if (!same_signature_type(callable->callable_result, callable->callable_result_class,
                             function->type, function->result_class))
        return 0;
    CallableParameter *signature = callable->callable_parameters;
    Binding *parameter = function->parameters;
    for (; signature && parameter; signature = signature->next, parameter = parameter->next) {
        if (!same_signature_type(signature->type, signature->class_type, parameter->type, parameter->class_type))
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
        if (meo_context->effect_discovery) {
            Binding *bound = receiver ? *receiver : ignored;
            expose_callback_receiver(bound);
            expression->exact_receiver = bound && sema_effects_exact_receiver(expression, bound);
        }
        if (!target)
            target = declaration->generic_template ?
                     specialize_reference(expression, declaration, callable) : declaration;
    } else if (!target) {
        if (!expression->type_arguments)
            target = ordinary_reference(name, callable);
        if (!target && generic_signature(name))
            target = specialize_reference(expression, NULL, callable);
    }
    if (!target || target->module_final || !callable_matches_function(callable, target)) {
        locate(name);
        fail("%s '%s' does not match callable '%s'", method ? "method" : "function",
             name.text, callable->name.text);
    }
    return expression->callable_target = target;
}
