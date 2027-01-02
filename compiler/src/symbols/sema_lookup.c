#include "../sema/sema_internal.h"
#include <string.h>
#include "../frontend/lexer_vocabulary.h"


/* Generated closures have their own receiver, but inherit lexical access. */
Class *access_class(void) {
    return meo_context->current_class && meo_context->current_class->generated_closure ?
        meo_context->current_class->methods->lexical_class : meo_context->current_class;
}

StructType *access_struct(void) {
    return meo_context->current_class && meo_context->current_class->generated_closure ?
        meo_context->current_class->methods->lexical_struct : meo_context->current_struct;
}

int member_access_reason(Class *owner, StructType *structure, const char *name, int restricted) {
    if (meo_private_name(name) && (structure ? access_struct() != structure : access_class() != owner))
        return 1;
    if (restricted && (!owner || !access_class() || !is_subclass(access_class(), owner)))
        return 2;
    return 0;
}

Function *find_struct_method(StructType *structure, const char *name) {
    for (Function *method = structure->methods; method; method = method->next)
        if (equal(method->name.text, name))
            return method;
    return NULL;
}

Function *resolve_struct_method(Expression *e, StructType *structure) {
    if (!structure->enum_type)
        fail("struct '%s' has no method '%s'", structure->name.text, e->token.text);
    if (e->weak_access)
        fail("enum methods use '.' on a non-null value");
    Function *method = find_struct_method(structure, e->token.text);
    if (method && method->static_method)
        method = NULL;
    if (!method)
        fail("enum '%s' has no method '%s'", structure->name.text, e->token.text);
    require_method_generics(e, method);
    if (member_access_reason(NULL, structure, method->name.text, 0))
        fail("method '%s' is private", method->name.text);
    return method;
}

Function *resolve_enum_static_method(Expression *e, StructType *enumeration) {
    if (!enumeration || !enumeration->enum_type)
        return NULL;
    for (Function *method = enumeration->methods; method; method = method->next) {
        if (method->static_method && equal(method->name.text, e->token.text)) {
            require_method_generics(e, method);
            if (e->weak_access) {
                locate(e->token);
                fail("static methods require '.'");
            }
            if (member_access_reason(NULL, enumeration, method->name.text, 0))
                fail("method '%s' is private", method->name.text);
            return method;
        }
    }
    return NULL;
}

Binding *find_local(const char *name) {
    for (Binding *local = meo_context->locals; local; local = local->next)
        if (equal(local->name, name))
            return local;
    return NULL;
}

/* A flow view or a replayed finally binding is not the declaration.
   Match only the original identity within the currently active scope. */
Binding *find_local_declaration(BindingId id) {
    if (!id) return NULL;
    for (Binding *local = meo_context->locals; local; local = local->next)
        if (local->id == id) return local;
    return NULL;
}

static void bind_local(BindingId id, const char *name, Type type) {
    Binding *local;
    require_variable_type(type, name);
    /* Lowering may revisit the same finally declaration after scope exit.
       Different declarations still cannot reuse a name in this function. */
    int repeated = 0;
    for (Binding *previous = meo_context->declared; previous; previous = previous->next_declared) {
        if (!equal(previous->name, name)) continue;
        if (previous->id != id || previous->type != type || find_local(name))
            fail("duplicate variable '%s'", name);
        repeated = 1;
        break;
    }
    local = allocate(sizeof(*local));
    *local = (Binding){.id = id, .name = name, .type = type, .next = meo_context->locals, .next_declared = meo_context->declared};
    meo_context->locals = local;
    if (!repeated) meo_context->declared = local;
}

void bind_token(const Token *declaration, Type type) {
    bind_local(declaration, declaration->text, type);
    meo_context->locals->declaration = *declaration;
    semantic_observe(MEO_SEMANTIC_LOCAL_DECLARATION, declaration, type,
                     declaration, meo_context->semantic_function);
}

void bind_receiver(Function *function, Type type) {
    bind_local(function, "this", type);
    meo_context->locals->class_type = function->owner;
}

Type declaration_type(Statement *s, Class **owner) {
    Type type = s->type;
    *owner = NULL;
    if (s->kind == OBSERVE && s->class_name.generic_type && generic_alias_export(s->class_name) >= 0)
        type = find_struct(s->class_name)->type;
    if (!type) {
        type = s->kind == OBSERVE && s->runtime_type != RT_NATIVE_BUFFER ? WEAK : OBJECT;
        if (!s->runtime_type) *owner = reference_class(s->class_name, s->list_type);
    }
    return type;
}

void bind_declaration(Statement *s, Type type, Class *owner) {
    Binding *buffer = NULL;
    if (s->kind == OBSERVE && s->runtime_type == RT_NATIVE_BUFFER) {
        if (s->value && s->value->kind == VARIABLE)
            buffer = find_local(s->value->token.text);
        if (!buffer || buffer->runtime_type != RT_NATIVE_BUFFER || buffer->type != OBJECT) {
            locate(s->token);
            fail("scoped NativeBuffer reference requires a local buffer or parameter");
        }
    }
    bind_token(&s->token, type);
    if (buffer) {
        meo_context->locals->borrow_root = buffer->borrow_root ? buffer->borrow_root : buffer;
        meo_context->locals->buffer_mode = buffer->buffer_mode == BUFFER_READ ? BUFFER_READ : BUFFER_MUT;
    }
    meo_context->locals->final_site = s->final_site;
    meo_context->locals->class_type = owner;
    meo_context->locals->list_type = s->list_type;
    meo_context->locals->runtime_type = s->runtime_type;
    if (s->runtime_type) meo_context->locals->class_name = s->class_name;
    meo_context->locals->owned_here = s->kind == OWN;
    meo_context->locals->closure_owner = s->kind == OWN && type != OBJECT;
}

void bind_catch(CatchClause *c) {
    if (c->binding.text) {
        bind_token(&c->binding, intern_struct(c->type_name)->type);
        meo_context->locals->exception_value = 1;
    }
}

void bind_parameter(Binding *parameter) {
    parameter->id = parameter;
    bind_local(parameter->id, parameter->name, parameter->type);
    meo_context->locals->final_site = parameter->final_site;
    meo_context->locals->captured_snapshot = parameter->captured_snapshot;
    meo_context->locals->class_type = parameter->class_type;
    meo_context->locals->list_type = parameter->list_type;
    meo_context->locals->runtime_type = parameter->runtime_type;
    meo_context->locals->buffer_mode = parameter->buffer_mode;
    if (parameter->runtime_type == RT_NATIVE_VIEW)
        meo_context->locals->native_resource_const = parameter->native_resource_const;
    meo_context->locals->exception_value = parameter->exception_value;
    if (parameter->resource_mode) {
        meo_context->locals->resource_mode = parameter->resource_mode;
        meo_context->locals->native_resource_contract = parameter->native_resource_contract;
        meo_context->locals->native_resource_release = parameter->native_resource_release;
        meo_context->locals->native_resource_pointee = parameter->native_resource_pointee;
        meo_context->locals->native_resource_const = parameter->native_resource_const;
    }
    if (parameter->declaration.text)
        semantic_observe(MEO_SEMANTIC_PARAMETER_DECLARATION,
                         &parameter->declaration, parameter->type,
                         parameter, meo_context->semantic_function);
}

void bind_parameters(Function *function) {
    for (Binding *p = function->parameters; p; p = p->next)
        bind_parameter(p);
}

void reset_bindings(void) {
    meo_context->current_flow = (FlowState){0};
    flow_invalidate_receiver();
    meo_context->locals = NULL;
    meo_context->declared = NULL;
}

void bind_switch_pattern(SwitchPattern *pattern) {
    if (pattern->kind == SWITCH_TYPE && pattern->binding.text) {
        bind_token(&pattern->binding, WEAK);
        meo_context->locals->class_type = require_class(pattern->type_name);
    }
}

Type switch_arm_type(Expression *expression, SwitchArm *arm, int exact) {
    SemanticScope outer = save_scope();
    FlowArms scope = flow_begin_arms(expression->left, expression->switch_arms);
    flow_enter_arm(&scope, arm->pattern);
    Type result = exact ? expression_value_type(arm->result) : hint(arm->result);
    restore_scope(outer);
    return result;
}

SemanticScope save_scope(void) {
    return (SemanticScope){meo_context->locals, meo_context->declared,
                           meo_context->current_flow,
                           meo_context->current_this_live,
                           meo_context->semantic_function};
}

/* Probes may need lexical lookup before capture selection. Neither probes
   nor closure bodies may assume or modify the caller's flow facts. */
SemanticScope enter_lambda_scope(Function *lambda) {
    SemanticScope outer = save_scope();
    reset_bindings();
    meo_context->semantic_function = lambda;
    meo_context->locals = lambda->closure_signature ? lambda->captures : outer.locals;
    bind_parameters(lambda);
    return outer;
}

void restore_scope(SemanticScope outer) {
    meo_context->locals = outer.locals;
    meo_context->declared = outer.declared;
    meo_context->current_flow = outer.flow;
    meo_context->current_this_live = outer.this_live;
    meo_context->semantic_function = outer.semantic_function;
}

#define MATCH_OPERATOR(word, level) if (equal(op, word)) return 1;
int comparison(const char *op) {
    MEO_VOCABULARY_COMPARISONS(MATCH_OPERATOR)
    return 0;
}

int shift_operator(const char *op) {
    MEO_VOCABULARY_SHIFTS(MATCH_OPERATOR)
    return 0;
}

int bit_operator(const char *op) {
    MEO_VOCABULARY_MASKS(MATCH_OPERATOR)
    return shift_operator(op);
}
#undef MATCH_OPERATOR

/* Functions are appended during parsing, default binding and specialization.
   Track the next link, not a snapshot of its value. Keep declaration order
   within each bucket so arity and duplicate diagnostics retain precedence. */
static FunctionBucket *bucket_for(const char *name) {
    unsigned hash = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        hash = hash * 33u + *p;
    return &meo_context->function_index[hash % (sizeof meo_context->function_index / sizeof *meo_context->function_index)];
}

Function *function_bucket(const char *name) {
    while (*meo_context->unindexed) {
        Function *next = *meo_context->unindexed;
        FunctionBucket *bucket = bucket_for(next->name.text);
        if (bucket->last) bucket->last->next_in_bucket = next;
        else bucket->first = next;
        next->next_in_bucket = NULL;
        bucket->last = next;
        meo_context->unindexed = &next->next;
    }
    return bucket_for(name)->first;
}

static Function *lookup_function(Token name, const unsigned *arity) {
    DeclarationName key = declaration_name(name);
    for (Function *function = function_bucket(key.name); function; function = function->next_in_bucket)
        if (!function->generic_instance && same_name_key(declaration_name(function->name), key) &&
            (!arity || parameter_count(function) == *arity))
            return function;
    return NULL;
}

Function *find_function(Token name) {
    return lookup_function(name, NULL);
}

unsigned parameter_count(Function *function) {
    unsigned count = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        ++count;
    return count;
}

Function *find_function_with_arity(Token name, unsigned count) {
    return lookup_function(name, &count);
}

Function *find_function_call(Expression *call) {
    if (call->specialization)
        return call->specialization;
    if (call->left && call->left->kind == VARIABLE && call->left->specialization)
        return call->specialization = call->left->specialization;
    unsigned count = 0;
    for (Expression *argument = call->arguments; argument; argument = argument->next)
        ++count;
    Function *function = find_function_with_arity(call->token, count);
    if (function && function->module_final && !call->final_read)
        fail("module final '%s' is a value and cannot be called", call->token.text);
    if (function)
        require_visible(call->token, function->exported);
    return function;
}

unsigned call_arity(Expression *args) {
    unsigned n = 0;
    for (; args; args = args->next) ++n;
    return n;
}

int class_initializer(Function *fn) {
    return fn && fn->owner && fn->owner->constructor && equal(fn->name.text, "constructor");
}

Function *class_constructor(Class *owner, Expression *args) {
    Function *first = owner ? owner->constructor : NULL;
    if (!first || !first->next_constructor) return first;
    unsigned arity = call_arity(args);
    for (Function *fn = first; fn; fn = fn->next_constructor)
        if (parameter_count(fn) == arity) return fn;
    fail("no constructor for '%s' with %u arguments", owner->name.text, arity);
    return NULL;
}

Function *method_at_arity(Class *owner, const char *name, unsigned arity) {
    for (; owner; owner = owner->base)
        for (Function *fn = owner->methods; fn; fn = fn->next)
            if (equal(fn->name.text, name) && parameter_count(fn) == arity)
                return fn;
    return NULL;
}

Function *find_own_method(Class *owner, const char *name) {
    for (Function *method = owner->methods; method; method = method->next)
        if (equal(method->name.text, name))
            return method;
    return NULL;
}

Function *find_method(Class *owner, const char *name) {
    for (; owner; owner = owner->base) {
        Function *method = find_own_method(owner, name);
        if (method)
            return method;
    }
    return NULL;
}

Binding *find_field(Class *owner, const char *name) {
    for (; owner; owner = owner->base)
        for (Binding *field = owner->fields; field; field = field->next)
            if (equal(field->name, name))
                return field;
    return NULL;
}

Binding *find_static_field(Class *owner, const char *name) {
    for (; owner; owner = owner->base)
        for (Binding *field = owner->static_fields; field; field = field->next)
            if (equal(field->name, name))
                return field;
    return NULL;
}

static void check_member_access(Class *owner, const char *name, const char *kind, int protected_member) {
    int reason = member_access_reason(owner, NULL, name, protected_member);
    if (reason == 1)
        fail("%s '%s' is private", kind, name);
    if (reason == 2)
        fail("%s '%s' is protected", kind, name);
}

Class *receiver_access_class(Binding *receiver) {
    if (!receiver || !receiver->class_type) return NULL;
    if (receiver->class_type->interface_type)
        for (const TypeView *v = receiver->other_views; v; v = v->next)
            if (!v->type->interface_type) return v->type;
    return receiver->class_type;
}

int receiver_allows_methods(const Binding *receiver) {
    return !receiver || receiver->type != OBJECT || !receiver->name || !equal(receiver->name, "this");
}

Class *base_method_scope(Binding *receiver) {
    Class *scope = access_class();
    return scope && scope->base && receiver && receiver->type == WEAK &&
           receiver->class_type == scope ? scope->base : NULL;
}

int base_method_callable(Function *method) {
    return method && !method->abstract_method && !method->static_method;
}

static Function *receiver_method(Binding *receiver, const char *name) {
    Function *method = find_method(receiver->class_type, name);
    for (const TypeView *v = receiver->other_views; !method && v; v = v->next)
        method = find_method(v->type, name);
    return method;
}

/* Select before generic instantiation and virtual dispatch. Retain the
   single-declaration diagnostic for missing or excess arguments. */
static Function *select_method(Expression *call, Class *type) {
    const char *name = call->token.text;
    Function *first = find_method(type, name);
    if (!first) return NULL;
    if (call->kind == FIELD) {
        for (Class *c = type; c; c = c->base)
            for (Function *m = c->methods; m; m = m->next)
                if (equal(m->name.text, name) && parameter_count(m) != parameter_count(first))
                    fail("ambiguous overloaded method reference '%s'", name);
        return first;
    }
    Function *selected = method_at_arity(type, name, call_arity(call->arguments));
    return selected ? selected : first;
}

int protected_receiver_accessible(Class *declaring, Class *receiver) {
    Class *context = access_class();
    return !context || context == declaring || !is_subclass(context, declaring) || is_subclass(receiver, context);
}

static void check_protected_receiver(Class *declaring, Class *receiver, const char *name) {
    Class *context = access_class();
    if (!protected_receiver_accessible(declaring, receiver))
        fail("protected member '%s' requires a receiver of class '%s' or a subclass", name, context->name.text);
}

static Function *check_method_access(Expression *e, Function *method, int static_call) {
    require_method_generics(e, method);
    if (method->static_method && !static_call)
        fail("static method '%s' must be called on its class", method->name.text);
    if (!method->static_method && static_call)
        fail("instance method '%s' requires an object receiver", method->name.text);
    check_member_access(method->owner, method->name.text, "method", method->protected_member);
    return method;
}

Function *resolve_method(Expression *e, Binding *receiver) {
    Function *method;
    if (!receiver_allows_methods(receiver))
        fail("constructor 'this' cannot call instance methods");
    if ((receiver->type != OBJECT) != e->weak_access)
        fail("use '%s' for this method call", receiver->type == OBJECT ? "." : "?.");
    if (e->base_call) {
        Class *base = base_method_scope(receiver);
        if (!base)
            fail("super?. requires a derived instance method");
        method = select_method(e, base);
        if (!base_method_callable(method))
            fail("super?. requires a concrete base method '%s'", e->token.text);
    } else {
        method = select_method(e, receiver->class_type);
        for (const TypeView *v = receiver->other_views; v && !method; v = v->next)
            method = select_method(e, v->type);
        if (method && method->protected_member)
            check_protected_receiver(method->owner, receiver_access_class(receiver), method->name.text);
    }
    if (!method)
        fail("class '%s' has no method '%s'", receiver->class_type->name.text, e->token.text);
    return check_method_access(e, method, 0);
}

Function *resolve_static_method(Expression *e, Class *owner) {
    if (e->weak_access) {
        locate(e->token);
        fail("static methods require '.'");
    }
    require_visible(e->left->token, owner->exported);
    Function *method = select_method(e, owner);
    if (!method)
        fail("class '%s' has no static method '%s'", owner->name.text, e->token.text);
    return check_method_access(e, method, 1);
}

Class *find_class(Token name) {
    Class *found = NULL;
    if (name.generic_type) {
        found = generic_alias_export(name) >= 0 ? NULL : resolve_generic_class(name.generic_type);
    } else {
        for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
            if (same_declaration_name(class_type->name, name)) {
                found = class_type;
                break;
            }
    }
    if (found)
        semantic_observe(MEO_SEMANTIC_CLASS_REFERENCE, &name, INVALID,
                         found, NULL);
    return found;
}

Class *require_class(Token name) {
    Class *class_type = find_class(name);
    if (!class_type) {
        locate(name);
        StructType *structure = find_struct(name);
        if (structure && structure->native_opaque)
            fail("opaque C struct '%s' cannot be used as an object reference", name.text);
        if (find_struct(name))
            fail("type '%s' is a value and cannot be used as an object reference", name.text);
        if (generic_interface_export(name) >= 0)
            fail("generic interface '%s' requires explicit type arguments", name.text);
        if (generic_class_export(name) >= 0)
            fail("generic class '%s' requires explicit type arguments", name.text);
        fail("unknown class '%s'", name.text);
    }
    require_visible(name, class_type->exported);
    return class_type;
}

int is_subclass(Class *actual, Class *expected) {
    for (; actual; actual = actual->base)
        if (actual == expected)
            return 1;
    return 0;
}

int implements_interface(Class *actual, Class *interface_type) {
    for (; actual; actual = actual->base)
        for (InterfaceLink *link = actual->interfaces; link; link = link->next)
            if (link->type == interface_type)
                return 1;
    return 0;
}

void require_concrete(Class *class_type) {
    if (class_type->interface_type)
        fail("cannot construct interface '%s'", class_type->name.text);
    if (class_type->abstract_class)
        fail("cannot construct abstract class '%s'", class_type->name.text);
}



int reference_assignable(Class *actual, Class *expected) {
    return actual && expected && (is_subclass(actual, expected) ||
        (expected->interface_type && implements_interface(actual, expected)));
}

Class *weak_result_class(Function *function) {
    if (!function || function->type != WEAK)
        return NULL;
    if (!function->result_class)
        function->result_class = require_class(function->result_class_name);
    return function->result_class;
}

Function *lookup_result_method(Expression *e) {
    Function *method = NULL;
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *owner = find_class(e->left->token);
        if (owner)
            method = resolve_static_method(e, owner);
        else {
            StructType *enumeration = find_struct(e->left->token);
            if (enumeration && enumeration->enum_type)
                method = resolve_enum_static_method(e, enumeration);
        }
    }
    if (!method) {
        Type type = hint(e->left);
        StructType *structure = struct_for_type(type);
        /* Endpoints are compiler intrinsics, including when a field is
           selected directly from a receive result. */
        if (structure && structure->endpoint_message) {
            require_channel_operation(e, NULL, structure);
            return NULL;
        }
        if (structure)
            method = resolve_struct_method(e, structure);
        else {
            Binding *owner = lookup_binding(e->left);
            if (owner && owner->class_type && !owner->list_type)
                method = resolve_method(e, owner);
        }
    }
    return method;
}

static Binding *lookup_binding_context(Expression *e, Class *expected) {
    Binding *binding = NULL;
    if (e->kind == PROJECT_WEAK) {
        Expression *operand = e->left;
        Binding *slot = projection_storage(operand);
        locate(e->token);
        if (!slot || slot->callable_signature ||
            (!slot->class_type && !slot->list_type) ||
            (slot->class_type && slot->class_type->channel_message))
            fail("'&' requires a strong owner or embedded field or directly indexed embedded element");
        checked_reference_source(operand, slot->class_type, slot->list_type);
        binding = allocate(sizeof(*binding));
        binding->type = WEAK;
        binding->class_type = slot->class_type;
        binding->list_type = slot->list_type;
    } else if (e->kind == VARIABLE) {
        binding = flow_read(find_local(e->token.text));
    } else if (e->kind == CALL || e->kind == METHOD || e->kind == CAST) {
        Class *result = NULL;
        if (e->kind == CAST)
            result = require_class(e->token);
        else if (e->kind == METHOD) {
            Function *method = lookup_result_method(e);
            if (method)
                result = weak_result_class(resolve_call_target(e, method, INVALID, expected, 1));
        } else {
            Binding *local;
            StructType *callable = callable_receiver(e, &local);
            if (callable)
                result = callable->callable_result == WEAK ? callable->callable_result_class : NULL;
            else
                result = weak_result_class(resolve_call_target(e, NULL, INVALID, expected, 1));
        }
        if (result) {
            binding = allocate(sizeof(*binding));
            binding->type = WEAK;
            binding->class_type = result;
        }
    } else if (e->kind == FIELD)
        binding = resolve_field(e);
    else if (e->kind == INDEX) {
        CollectionMember item = resolve_index(e, 0).item;
        if (item.type != WEAK && item.type != EMBEDDED)
            return NULL;
        binding = allocate(sizeof(*binding));
        binding->type = item.type;
        binding->class_type = item.referent;
        binding->list_type = item.child;
    }
    return binding;
}

Binding *lookup_binding(Expression *e) {
    return lookup_binding_context(e, NULL);
}

Binding *object_binding_expected(Expression *e, Class *expected) {
    Binding *binding = lookup_binding_context(e, expected);
    if (!binding || (!binding->class_type && !binding->list_type && !binding->runtime_type))
        fail("expected a managed object reference");
    return binding;
}

Binding *object_binding(Expression *e) {
    return object_binding_expected(e, NULL);
}

Binding *checked_reference_source(Expression *e, Class *expected, int list_type) {
    Binding *source = object_binding(e);
    if (resource_borrowed(source)) fail("weak resource parameter cannot escape");
    ReferenceRelation relation = weak_reference_relation(source, expected, list_type);
    if (relation == REFERENCE_MATCH) {
        if (source->type == OBJECT && source->name && equal(source->name, "this"))
            fail("constructor 'this' cannot escape");
        return source;
    }
    if (relation == REFERENCE_WRONG_VIEW)
        fail("expected weak reference to '%s', got '%s'", expected->name.text,
             source->class_type->name.text);
    fail("weak reference requires a matching object or embedded-list type");
    return NULL;
}

Function *resolve_bound_method(Expression *e, Binding **receiver) {
    if (!e || e->kind != FIELD)
        return NULL;
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *type = find_class(e->left->token);
        if (type && !find_static_field(type, e->token.text) && find_method(type, e->token.text)) {
            if (e->weak_access)
                fail("static method references require '.'");
            *receiver = NULL;
            return resolve_static_method(e, type);
        }
    }
    Binding *owner = lookup_binding(e->left);
    if (!owner || !owner->class_type || owner->list_type ||
        find_field(receiver_access_class(owner), e->token.text) ||
        find_static_field(receiver_access_class(owner), e->token.text) ||
        !receiver_method(owner, e->token.text))
        return NULL;
    *receiver = owner;
    return resolve_method(e, owner);
}

Class *reference_class(Token name, int list_type) {
    while (nested_list(list_type))
        list_type = nested_list_child(list_type);
    if (map_or_set_tag(list_type) || value_list(list_type))
        return NULL;
    Class *type = require_class(name);
    if (list_type == LIST_EMBED && type->interface_type)
        fail("an embedded list requires a class element type");
    return type;
}

int matches_embedded_constructor(Expression *creation, Class *leaf, int tag) {
    if (!creation || creation->kind != NEW_OBJECT || creation->runtime_type || creation->list_type != tag)
        return 0;
    Class *actual = reference_class(creation->token, tag);
    return tag ? actual == leaf : leaf && is_subclass(actual, leaf);
}

Class *construction_type(Expression *creation, Class *declared, int tag) {
    if (tag) return declared;
    Class *actual = require_class(creation->token);
    if (!is_subclass(actual, declared)) fail("incompatible class constructor");
    require_concrete(actual);
    return actual;
}

static void check_receiver_syntax(Expression *e, Binding *receiver, ReferenceTraits traits) {
    if (resource_borrowed(receiver)) {
        if (!e->weak_access) fail("weak resource parameter methods require '?.'");
    } else if (receiver->native_resource_contract.text) {
        if (e->weak_access)
            fail("owning NativeResource field methods use '.'");
    } else if ((receiver->type != OBJECT) != e->weak_access) {
        const char *name = traits.kind == REF_RUNTIME ? traits.name : "list";
        if (e->kind == INDEX)
            fail("use %s for this %s index", receiver->type == OBJECT ? "'[index]'" : "'?.[index]'", name);
        fail("use '%s' for this %s method", receiver->type == OBJECT ? "." : "?.", name);
    }
}

ReferenceKind check_builtin_index(Expression *e, Binding *receiver, int write) {
    ReferenceTraits traits = reference_traits(receiver->list_type, receiver->runtime_type);
    if (!(traits.capabilities & (write ? REF_INDEX_WRITE : REF_INDEX_READ))) {
        if (traits.kind == REF_SET)
            fail("set elements are accessed with contains() or for-in");
        if (traits.kind == REF_LIST)
            fail("embedded list elements cannot be assigned; '%s' owns its elements (line %d). "
                 "Use replaceAt with a fresh constructor. Weak references to the old element expire",
                 receiver->name, receiver->declaration.line);
        if (traits.map && traits.map->stream_value)
            fail("TCP stream maps do not expose stream references; use map[key]?.readAsync or writeAsync");
        if (traits.kind == REF_MAP)
            fail("embedded map elements require insert or replace with a constructor");
        if (traits.kind == REF_UNTAGGED)
            fail("user-defined indexing requires an explicit indexed clause");
        fail("%s does not support indexing", traits.name);
    }
    check_receiver_syntax(e, receiver, traits);
    if (write && receiver->runtime_type == RT_NATIVE_BUFFER) require_buffer_write(receiver);
    if (write && receiver->runtime_type == RT_NATIVE_VIEW && receiver->native_resource_const)
        fail("cannot write through a read-only NativeView");
    return traits.kind;
}

/* Only an immediate indexed method receiver can observe a stream. A
   standalone index never produces a first-class reference. */
Binding *indexed_stream_map(Expression *call) {
    Expression *index = call->left;
    if (index->kind != INDEX || index->left->kind != FIELD) return NULL;
    Binding *field = lookup_binding(index->left);
    if (!field || !field->static_member || !map_or_set_tag(field->list_type)) return NULL;
    return map_type(field->list_type)->stream_value ? field : NULL;
}

BuiltinMethod resolve_builtin_method(Expression *e, Binding *receiver) {
    ReferenceTraits traits = reference_traits(receiver->list_type, receiver->runtime_type);
    if (traits.kind == REF_UNTAGGED)
        fail("expected a built-in receiver");
    require_method_generics(e, NULL);
    if (traits.map && traits.map->stream_value && e->left->kind == INDEX) {
        if (e->left->weak_access || !e->weak_access)
            fail("TCP stream access requires map[key]?.%s(...)", e->token.text);
    } else {
        check_receiver_syntax(e, receiver, traits);
    }
    require_positional_arguments(e);
    return builtin_method_signature(e, receiver, traits);
}

/* Read-only probes and discovery must agree on the declared access.
   Only discovery rewrites a custom access to its method call. */
IndexAccess resolve_index(Expression *e, int write) {
    Binding *array = native_index_field(e, write);
    if (array)
        return (IndexAccess){.key = {INTEGER, 0, NULL}, .item = {array->type, 0, NULL}, .array = array};
    Binding *receiver = object_binding(e->left);
    Function *method = index_accessor(e, receiver, write);
    if (method)
        return (IndexAccess){.method = method, .item = {method->type, 0, weak_result_class(method)}};
    CollectionMember integer = {INTEGER, 0, NULL};
    if (check_builtin_index(e, receiver, write) == REF_RUNTIME)
        return (IndexAccess){NULL, integer, integer, 0};
    CollectionShape shape = collection_shape(receiver->list_type, receiver->class_type);
    if (shape.count == 2) return (IndexAccess){NULL, shape.members[0], shape.members[1], 1};
    return (IndexAccess){NULL, integer, shape.members[0], 0};
}

void require_struct_field_access(StructType *structure, Binding *field) {
    if (member_access_reason(NULL, structure, field->name, 0))
        fail("field '%s' is private", field->name);
}

static Binding *record_field_reference(Expression *e, Binding *field) {
    Type type = field ? field->type : INVALID;
    if (field && type == EMBEDDED && !read_ownership(e, field))
        type = WEAK;
    else if (field)
        type = guarded_read_type(e, type);
    semantic_observe(MEO_SEMANTIC_FIELD_REFERENCE, &e->token, type, field, NULL);
    return field;
}

static Binding *resolve_member(Expression *e) {
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *class_type = find_class(e->left->token);
        if (class_type) {
            require_visible(e->left->token, class_type->exported);
            Binding *field = find_static_field(class_type, e->token.text);
            if (!field)
                fail("class '%s' has no static property '%s'", class_type->name.text, e->token.text);
            if (e->weak_access)
                fail("static properties use '.'");
            check_member_access(field->declaring_class, field->name, "property", field->protected_member);
            return record_field_reference(e, field);
        }
    }
    Binding *owner = lookup_binding(e->left);
    StructType *structure = struct_for_type(base_value_type(owner ? owner->type : hint(e->left)));
    if (structure) {
        if (e->weak_access)
            fail("struct fields use '.'");
        for (Binding *field = structure->fields; field; field = field->next) {
            if (equal(field->name, e->token.text)) {
                require_struct_field_access(structure, field);
                return record_field_reference(e, field);
            }
        }
        fail("struct '%s' has no field '%s'", structure->name.text, e->token.text);
    }
    if (!owner || !owner->class_type)
        fail("expected a managed object or struct value");
    if (owner->list_type)
        fail("a list has no field '%s'", e->token.text);
    if (owner->type == WEAK && !e->weak_access && owner->declaration.line) {
        locate(e->token);
        fail("use '?.' for weak field access; '%s' declared on line %d can expire when its owner "
             "leaves scope or replaces the target. Handle absence with ?? and a fallback", owner->name, owner->declaration.line);
    }
    if ((owner->type != OBJECT) != e->weak_access)
        fail("use '%s' for %s field access", owner->type == OBJECT ? "." : "?.",
             owner->type == WEAK ? "weak" : owner->type == EMBEDDED ? "embedded" : "strong");
    Binding *field = find_field(receiver_access_class(owner), e->token.text);
    if (!field && find_static_field(receiver_access_class(owner), e->token.text))
        fail("static property '%s' must be accessed on its class", e->token.text);
    if (!field)
        fail("class '%s' has no field '%s'", owner->class_type->name.text, e->token.text);
    check_member_access(field->declaring_class, field->name, "field", field->protected_member);
    if (field->protected_member)
        check_protected_receiver(field->declaring_class, receiver_access_class(owner), field->name);
    return record_field_reference(e, field);
}

Binding *resolve_field(Expression *e) {
    Binding *field = resolve_member(e);
    if (field->native_field_count)
        fail("inline C array field '%s' requires an index", field->name);
    return field;
}

/* Only the immediately enclosing index may consume inline storage. The
   field never acquires a pointer, collection identity or standalone value. */
Binding *native_index_field(Expression *e, int write) {
    if (e->left->kind != FIELD) return NULL;
    Binding *field = resolve_member(e->left);
    if (!field->native_field_count) return NULL;
    if (e->weak_access || e->left->type_arguments)
        fail("inline C array fields require ordinary indexing");
    if (write) {
        require_field_write(e->left, field);
        Expression *place = e->left->left;
        while (place->kind == FIELD && !place->weak_access)
            place = place->left;
        if (place->kind != VARIABLE)
            fail("inline C array assignment requires a mutable record");
    }
    return field;
}
