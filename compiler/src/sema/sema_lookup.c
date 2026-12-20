#include "sema_internal.h"
#include <string.h>

Binding *locals;
Class *current_class;
StructType *current_struct;
static Binding *declared;

Function *find_struct_method(StructType *structure, const char *name) {
    for (Function *method = structure->methods; method; method = method->next)
        if (equal(method->name.text, name))
            return method;
    return NULL;
}

Function *resolve_struct_method(Expression *e, StructType *structure) {
    if (e->weak_access)
        fail("struct methods use '.' on a non-null value");
    Function *method = find_struct_method(structure, e->token.text);
    if (method && method->static_method)
        method = NULL;
    if (!method)
        fail("struct '%s' has no method '%s'", structure->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (method->name.text[0] == '_' && current_struct != structure)
        fail("method '%s' is private", method->name.text);
    return method;
}

Function *resolve_enum_static_method(Expression *e, StructType *enumeration) {
    if (!enumeration || !enumeration->enum_type)
        return NULL;
    for (Function *method = enumeration->methods; method; method = method->next) {
        if (method->static_method && equal(method->name.text, e->token.text)) {
            if (method->name.text[0] == '_' && current_struct != enumeration)
                fail("method '%s' is private", method->name.text);
            return method;
        }
    }
    return NULL;
}

Binding *find_local(const char *name) {
    for (Binding *local = locals; local; local = local->next)
        if (equal(local->name, name))
            return local;
    return NULL;
}

void bind(const char *name, Type type) {
    Binding *local;
    if (type == VOID)
        fail("variable '%s' cannot have type void", name);
    /* A finally body is lowered on multiple exit paths. The lexer allocates
       distinct text for each identifier token, so only the very same
       declaration can reuse its name after its previous scope has ended. */
    int repeated = 0;
    for (Binding *previous = declared; previous; previous = previous->next_declared) {
        if (!equal(previous->name, name)) continue;
        if (previous->name != name || previous->type != type || find_local(name))
            fail("duplicate variable '%s'", name);
        repeated = 1;
        break;
    }
    local = allocate(sizeof(*local));
    *local = (Binding){name, type, locals, declared};
    locals = local;
    if (!repeated) declared = local;
}

void reset_bindings(void) {
    locals = NULL;
    declared = NULL;
}

int comparison(const char *operator) {
    return strchr("=!<>", *operator) != NULL;
}

Function *find_function(Token name) {
    for (Function *function = functions; function; function = function->next)
        if (!function->specialization_id && token_module(function->name) == token_module(name) &&
            equal(function->name.text, name.text))
            return function;
    return NULL;
}

unsigned parameter_count(Function *function) {
    unsigned count = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        ++count;
    return count;
}

Function *find_function_with_arity(Token name, unsigned count) {
    for (Function *function = functions; function; function = function->next)
        if (!function->specialization_id && token_module(function->name) == token_module(name) &&
            equal(function->name.text, name.text) && parameter_count(function) == count)
            return function;
    return NULL;
}

Function *find_function_call(Expression *call) {
    if (call->specialization)
        return call->specialization;
    unsigned count = 0;
    for (Expression *argument = call->arguments; argument; argument = argument->next)
        ++count;
    Function *function = find_function_with_arity(call->token, count);
    if (function)
        require_visible(call->token, function->exported);
    return function;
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
    if (name[0] == '_' && current_class != owner)
        fail("%s '%s' is private", kind, name);
    if (protected_member && !is_subclass(current_class, owner))
        fail("%s '%s' is protected", kind, name);
}

Function *resolve_method(Expression *e, Binding *receiver) {
    Function *method;
    if (receiver->type == OBJECT && equal(receiver->name, "this"))
        fail("constructor 'this' cannot call instance methods");
    if ((receiver->type != OBJECT) != e->weak_access)
        fail("use '%s' for this method call", receiver->type == OBJECT ? "." : "?.");
    method = find_method(receiver->class_type, e->token.text);
    if (!method)
        fail("class '%s' has no method '%s'", receiver->class_type->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (method->static_method)
        fail("static method '%s' must be called on its class", method->name.text);
    check_member_access(method->owner, method->name.text, "method", method->protected_member);
    return method;
}

Function *resolve_static_method(Expression *e, Class *owner) {
    require_visible(e->left->token, owner->exported);
    Function *method = find_method(owner, e->token.text);
    if (!method)
        fail("class '%s' has no static method '%s'", owner->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (!method->static_method)
        fail("instance method '%s' requires an object receiver", method->name.text);
    check_member_access(method->owner, method->name.text, "method", method->protected_member);
    return method;
}

Class *find_class(Token name) {
    if (name.generic_type)
        return generic_struct_export(name) >= 0 ? NULL : resolve_generic_class(name.generic_type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        if (token_module(class_type->name) == token_module(name) && equal(class_type->name.text, name.text))
            return class_type;
    return NULL;
}

Class *require_class(Token name) {
    Class *class_type = find_class(name);
    if (!class_type) {
        locate(name);
        StructType *structure = find_struct(name);
        if (structure && structure->native_opaque)
            fail("opaque C struct '%s' cannot be used as an object reference", name.text);
        if (find_struct(name))
            fail("struct '%s' is a value and cannot be used as an object reference", name.text);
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

static Binding *lookup_binding(Expression *e);

Class *weak_result_class(Function *function) {
    if (function->type != WEAK)
        return NULL;
    if (!function->result_class)
        function->result_class = require_class(function->result_class_name);
    return function->result_class;
}

static Function *lookup_result_method(Expression *e) {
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

static Binding *lookup_binding(Expression *e) {
    Binding *binding = NULL;
    if (e->kind == VARIABLE) {
        binding = find_local(e->token.text);
        if (binding && binding->smart_class) {
            Binding *narrowed = allocate(sizeof(*narrowed));
            *narrowed = *binding;
            narrowed->class_type = binding->smart_class;
            binding = narrowed;
        }
    } else if (e->kind == CALL) {
        Binding *local = e->left && e->left->kind == VARIABLE ?
                         find_local(e->left->token.text) : NULL;
        StructType *callable = struct_for_type(local ? local->type :
                                               e->left ? hint(e->left) : INVALID);
        Class *result = NULL;
        if (callable && callable->callable_type && callable->callable_result == WEAK) {
            result = callable->callable_result_class;
        } else if (!callable || !callable->callable_type) {
            Function *function = find_function_call(e);
            if (!function)
                function = infer_generic_call(e, INVALID, 1);
            if (function && function->type == WEAK)
                result = weak_result_class(function);
        }
        if (result) {
            binding = allocate(sizeof(*binding));
            binding->type = WEAK;
            binding->class_type = result;
        }
    } else if (e->kind == METHOD) {
        Function *method = lookup_result_method(e);
        if (method && method->generic_template)
            method = infer_generic_method(e, method, INVALID, 1);
        if (method && method->type == WEAK) {
            binding = allocate(sizeof(*binding));
            binding->type = WEAK;
            binding->class_type = weak_result_class(method);
        }
    } else if (e->kind == CAST) {
        binding = allocate(sizeof(*binding));
        binding->type = WEAK;
        binding->class_type = require_class(e->token);
    }
    else if (e->kind == FIELD)
        binding = resolve_field(e);
    else if (e->kind == INDEX) {
        Binding *list = resolve_list_receiver(e);
        if (list->list_type < 0) {
            MapType *map = map_type(list->list_type);
            if (map->value != WEAK && map->value != EMBEDDED)
                return NULL;
            binding = allocate(sizeof(*binding));
            binding->type = map->value;
            binding->class_type = map->referent;
            binding->list_type = map->value_collection;
            return binding;
        }
        if (list->list_type >= LIST_NATIVE_BUFFER)
            return NULL;
        binding = allocate(sizeof(*binding));
        binding->type = weak_list(list->list_type) ? WEAK : EMBEDDED;
        binding->list_type = nested_list_child(list->list_type);
        binding->class_type = list->class_type;
    }
    return binding;
}

Binding *object_binding(Expression *e) {
    Binding *binding = lookup_binding(e);
    if (!binding || (!binding->class_type && !binding->list_type))
        fail("expected a managed object reference");
    return binding;
}

Binding *object_binding_expected(Expression *e, Class *expected) {
    if (expected && !e->specialization) {
        if (e->kind == CALL && (!e->left || e->left->kind != VARIABLE ||
                                !find_local(e->left->token.text)) &&
            generic_signature(e->token))
            infer_generic_weak_call(e, expected, 1);
        else if (e->kind == METHOD) {
            Function *method = lookup_result_method(e);
            if (method && method->generic_template)
                infer_generic_weak_method(e, method, expected, 1);
        }
    }
    return object_binding(e);
}

Function *resolve_bound_method(Expression *e, Binding **receiver) {
    if (!e || e->kind != FIELD)
        return NULL;
    Binding *owner = lookup_binding(e->left);
    if (!owner || !owner->class_type || owner->list_type ||
        find_field(owner->class_type, e->token.text) ||
        find_static_field(owner->class_type, e->token.text) ||
        !find_method(owner->class_type, e->token.text))
        return NULL;
    *receiver = owner;
    return resolve_method(e, owner);
}

Class *reference_class(Token name, int list_type) {
    while (nested_list(list_type))
        list_type = nested_list_child(list_type);
    if (list_type < 0 || list_type >= LIST_NATIVE_BUFFER)
        return NULL;
    Class *type = require_class(name);
    if (list_type == LIST_EMBED && type->interface_type)
        fail("an embedded list requires a class element type");
    return type;
}

Binding *resolve_list_receiver(Expression *e) {
    Binding *receiver = object_binding(e->left);
    if (!receiver->list_type)
        fail("list operation requires List<embed T>");
    if (receiver->list_type == LIST_NATIVE_RESOURCE && e->kind == INDEX)
        fail("NativeResource does not support indexing");
    if ((tcp_type(receiver->list_type) || receiver->list_type == LIST_NATIVE_CALLBACK) && e->kind == INDEX)
        fail("%s does not support indexing", receiver->class_name.text);
    if (receiver->list_type == LIST_CHILD_PROCESS && e->kind == INDEX)
        fail("ChildProcess does not support indexing");
    if (receiver->list_type == LIST_UTF8_DECODER && e->kind == INDEX)
        fail("Utf8Decoder does not support indexing");
    if (receiver->list_type < 0 && map_type(receiver->list_type)->value == VOID && e->kind == INDEX)
        fail("set elements are accessed with contains() or for-in");
    if (resource_borrowed(receiver)) {
        if (!e->weak_access) fail("weak resource parameter methods require '?.'");
    } else if (receiver->native_resource_contract.text) {
        if (e->weak_access)
            fail("owning NativeResource field methods use '.'");
    } else if ((receiver->type != OBJECT) != e->weak_access) {
        if (e->kind == INDEX)
            fail("use %s for this list index", receiver->type == OBJECT ? "'[index]'" : "'?.[index]'");
        fail("use '%s' for this list method", receiver->type == OBJECT ? "." : "?.");
    }
    return receiver;
}

Binding *resolve_field(Expression *e) {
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
            return field;
        }
    }
    Binding *owner = lookup_binding(e->left);
    StructType *structure = struct_for_type(base_value_type(owner ? owner->type : hint(e->left)));
    if (structure) {
        if (e->weak_access)
            fail("struct fields use '.'");
        for (Binding *field = structure->fields; field; field = field->next) {
            if (equal(field->name, e->token.text)) {
                if (field->name[0] == '_' && current_struct != structure)
                    fail("field '%s' is private", field->name);
                return field;
            }
        }
        fail("struct '%s' has no field '%s'", structure->name.text, e->token.text);
    }
    if (!owner || !owner->class_type)
        fail("expected a managed object or struct value");
    if (owner->list_type)
        fail("a list has no field '%s'", e->token.text);
    if ((owner->type != OBJECT) != e->weak_access)
        fail("use '%s' for %s field access", owner->type == OBJECT ? "." : "?.",
             owner->type == WEAK ? "weak" : owner->type == EMBEDDED ? "embedded" : "strong");
    Binding *field = find_field(owner->class_type, e->token.text);
    if (!field && find_static_field(owner->class_type, e->token.text))
        fail("static property '%s' must be accessed on its class", e->token.text);
    if (!field)
        fail("class '%s' has no field '%s'", owner->class_type->name.text, e->token.text);
    check_member_access(field->declaring_class, field->name, "field", field->protected_member);
    return field;
}

