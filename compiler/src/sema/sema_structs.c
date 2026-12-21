#include "sema_internal.h"
#include <string.h>

StructType *struct_layouts;

static void require_copyable_collection(int tag) {
    CollectionShape shape = collection_shape(tag, NULL);
    if (!shape.count)
        fail("struct fields cannot own class instances; use a weak reference instead");
    for (unsigned i = 0; i < shape.count; ++i)
        if (shape.members[i].type == EMBEDDED)
            require_copyable_collection(shape.members[i].child);
}

static void check_message(Type type, int tag, unsigned depth) {
    if (depth > 128)
        fail("channel message nesting is recursive or too deep");
    if (type == EMBEDDED) {
        CollectionShape shape = collection_shape(tag, NULL);
        if (!shape.count || weak_list(tag))
            fail("channel messages cannot contain object references");
        for (unsigned i = 0; i < shape.count; ++i)
            check_message(shape.members[i].type, shape.members[i].child, depth + 1);
        return;
    }
    StructType *s = struct_for_type(base_value_type(type));
    if (type == WEAK || type == OBJECT || is_native_pointer(type) ||
        (s && (s->native_struct || s->native_opaque || s->exception_type || s->callable_type || s->endpoint_message)))
        fail("channel messages require values without references, handles or endpoints");
    if (s)
        for (Binding *field = s->fields; field; field = field->next)
            check_message(field->type, field->list_type, depth + 1);
}

void validate_message_argument(Type type, Token use) {
    StructType *structure = struct_for_type(base_value_type(type));
    if (structure && !structure->ordered) {
        if (!structure->message_use.text)
            structure->message_use = use;
        return;
    }
    locate(use);
    check_message(type, 0, 0);
}

/* Explicit specializations can precede layout. Inferred ones may arrive
   afterwards. Check the same by-value storage in both cases. */
void validate_generic_value_storage(StructType *structure, Token use) {
    if (!structure->ordered) {
        if (!structure->generic_value_use.text)
            structure->generic_value_use = use;
        return;
    }
    if (structure->contains_native_pointer) {
        locate(use);
        fail("native pointers cannot be used as generic type arguments");
    }
}

void validate_structs(void) {
    StructType **tail = &struct_layouts;
    size_t remaining = 0;
    while (*tail)
        tail = &(*tail)->layout_next;
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (structure->ordered)
            continue;
        locate(structure->name);
        if (structure->endpoint_message)
            validate_message_argument(structure->endpoint_message->type, structure->name);
        if (!structure->defined && find_class(structure->name))
            fail("catch type '%s' is not an exception", structure->name.text);
        if (!structure->defined)
            fail("unknown struct '%s'", structure->name.text);
        if (structure->native_opaque && structure->value_use.text) {
            locate(structure->value_use);
            fail("opaque C struct '%s' is only usable through C pointer forms and NativeResource",
                 structure->name.text);
        }
        if (structure->native_struct)
            for (StructType *other = structs; other != structure; other = other->next)
                if (other->native_struct && equal(other->name.text, structure->name.text))
                    fail("duplicate C struct tag '%s'", structure->name.text);
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
        if (find_class(structure->name) || generic_class_export(structure->name) >= 0 ||
            find_function(structure->name) ||
            equal(structure->name.text, "print"))
            fail("struct '%s' conflicts with another declaration", structure->name.text);
        if (structure->callable_type) {
            Type result = base_value_type(structure->callable_result);
            StructType *result_type = struct_for_type(result);
            if (structure->callable_result == WEAK && !structure->callable_result_class)
                structure->callable_result_class = require_class(structure->callable_result_class_name);
            if (structure->callable_result != VOID &&
                structure->callable_result != WEAK &&
                (result < INTEGER ||
                 (result > TEXT && result != CHAR4 && !result_type) ||
                 (result_type && result_type->exception_type)))
                fail("callable '%s' must return void or a value type",
                     structure->name.text);
            for (CallableParameter *parameter = structure->callable_parameters;
                 parameter; parameter = parameter->next) {
                if (parameter->type == WEAK) {
                    parameter->class_type = reference_class(parameter->class_name, LIST_NONE);
                    require_visible(parameter->class_name, parameter->class_type->exported);
                } else {
                    StructType *parameter_type = struct_for_type(base_value_type(parameter->type));
                    Type type = base_value_type(parameter->type);
                    if (type < INTEGER ||
                        (type > TEXT && type != CHAR4 && !parameter_type) ||
                        (parameter_type && parameter_type->exception_type))
                        fail("callable '%s' parameters must be value types or weak object references",
                             structure->name.text);
                }
            }
            remaining++;
            continue;
        }
        for (Binding *field = structure->fields; field; field = field->next) {
            if (!structure->native_struct && !structure->exception_type &&
                (field->type == WEAK || field->type == EMBEDDED)) {
                if (field->type == EMBEDDED)
                    require_copyable_collection(field->list_type);
                field->class_type = reference_class(field->class_name, field->list_type);
                structure->managed = 1;
                continue;
            }
            Type type = base_value_type(field->type);
            StructType *field_type = struct_for_type(type);
            if (field_type && field_type->native_opaque)
                fail("opaque C struct '%s' cannot be stored in a field", field_type->name.text);
            if (structure->native_struct && field_type && !field_type->native_struct)
                fail("C struct field '%s' must use a native C struct type", field->name);
            if (structure->exception_type && type >= FIRST_STRUCT &&
                (!field_type || !field_type->enum_type))
                fail("exception field '%s' must be a primitive, string, or enum value", field->name);
            if (!structure->exception_type && field_type && field_type->exception_type)
                fail("exception values cannot be stored in fields");
            if ((type < INTEGER || (type > TEXT && type != CHAR4 && type < FIRST_STRUCT)) &&
                !(structure->native_struct && is_native_pointer(type)))
                fail("struct field '%s' requires a primitive, string, supported nullable, or struct value",
                     field->name);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            locate(method->name);
            if (find_struct_method(structure, method->name.text) != method)
                fail("duplicate method '%s'", method->name.text);
            for (Binding *field = structure->fields; field; field = field->next)
                if (equal(field->name, method->name.text))
                    fail("method '%s' conflicts with a field", method->name.text);
            validate_parameters(method);
        }
        if (structure->enum_type && structure->fields)
            fail("enum '%s' cannot have instance fields", structure->name.text);
        if (structure->constructor)
            validate_parameters(structure->constructor);
        remaining++;
    }
    while (remaining) {
        size_t before = remaining;
        for (StructType *structure = structs; structure; structure = structure->next) {
            if (structure->ordered)
                continue;
            int unresolved = 0;
            for (Binding *field = structure->fields; field; field = field->next) {
                StructType *dependency = struct_for_type(base_value_type(field->type));
                if (dependency && !dependency->ordered) {
                    unresolved = 1;
                    break;
                }
            }
            if (!unresolved && structure->callable_type) {
                StructType *dependency = struct_for_type(base_value_type(structure->callable_result));
                if (dependency && !dependency->ordered)
                    unresolved = 1;
                for (CallableParameter *parameter = structure->callable_parameters;
                     !unresolved && parameter; parameter = parameter->next) {
                    dependency = struct_for_type(base_value_type(parameter->type));
                    if (dependency && !dependency->ordered)
                        unresolved = 1;
                }
            }
            if (!unresolved) {
                for (Binding *member = structure->fields; member; member = member->next) {
                    StructType *nested = struct_for_type(base_value_type(member->type));
                    if (is_native_pointer(member->type) || (nested && nested->contains_native_pointer))
                        structure->contains_native_pointer = 1;
                    if (base_value_type(member->type) == TEXT || (nested && nested->managed))
                        structure->managed = 1;
                }
                if (structure->enum_type)
                    structure->managed = 0;
                if (structure->callable_type)
                    structure->managed = 1;
                structure->ordered = 1;
                validate_generic_layout(structure);
                *tail = structure;
                tail = &structure->layout_next;
                remaining--;
            }
        }
        if (remaining == before) {
            for (StructType *structure = structs; structure; structure = structure->next) {
                if (!structure->ordered) {
                    locate(structure->name);
                    fail("recursive inline struct '%s'", structure->name.text);
                }
            }
        }
    }
}

static int rooted_in_this(Expression *e) {
    while (e && (e->kind == FIELD || e->kind == INDEX))
        e = e->left;
    return e && e->kind == VARIABLE && equal(e->token.text, "this");
}

static StructType *receiver_path(StructType *owner, Expression *e, int *owned_collection) {
    if (e->kind == VARIABLE && equal(e->token.text, "this"))
        return owner;
    if (e->kind == FIELD || e->kind == INDEX) {
        StructType *parent = receiver_path(owner, e->left, owned_collection);
        if (parent)
            for (Binding *field = parent->fields; field; field = field->next)
                if (e->kind == FIELD && equal(field->name, e->token.text)) {
                    *owned_collection = field->type == EMBEDDED;
                    return struct_for_type(field->type);
                }
    }
    return NULL;
}

static int body_mutates(StructType *owner, Statement *s);

static int expression_mutates(StructType *owner, Expression *e) {
    if (!e)
        return 0;
    if (e->kind == METHOD) {
        int owned_collection = 0;
        StructType *receiver = receiver_path(owner, e->left, &owned_collection);
        if (owned_collection)
            return 1;
        Function *method = receiver ? find_struct_method(receiver, e->token.text) : NULL;
        if (method && method->mutates_receiver)
            return 1;
    }
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (expression_mutates(owner, arg))
            return 1;
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
        if (expression_mutates(owner, arm->result) || body_mutates(owner, arm->body))
            return 1;
    return expression_mutates(owner, e->left) || expression_mutates(owner, e->right) ||
           expression_mutates(owner, e->named_value);
}

static int body_mutates(StructType *owner, Statement *s) {
    for (; s; s = s->next) {
        if ((s->kind == ASSIGN && rooted_in_this(s->destination)) ||
            expression_mutates(owner, s->destination) || expression_mutates(owner, s->value) ||
            body_mutates(owner, s->body) || body_mutates(owner, s->alternative) ||
            body_mutates(owner, s->finally_body))
            return 1;
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            if (expression_mutates(owner, arm->result) || body_mutates(owner, arm->body))
                return 1;
        for (CatchClause *clause = s->catches; clause; clause = clause->next)
            if (body_mutates(owner, clause->body))
                return 1;
    }
    return 0;
}

void infer_struct_mutation(void) {
    int changed;
    do {
        changed = 0;
        for (StructType *structure = structs; structure; structure = structure->next)
            for (Function *method = structure->methods; method; method = method->next)
                if (!method->mutates_receiver && body_mutates(structure, method->body)) {
                    method->mutates_receiver = 1;
                    changed = 1;
                }
    } while (changed);
}

void validate_late_generic_structs(void) {
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (!structure->ordered) {
            validate_structs();
            infer_struct_mutation();
            break;
        }
    }
}

