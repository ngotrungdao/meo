#include "sema_internal.h"


void validate_structs(void) {
    StructType **tail = &meo_context->struct_layouts;
    size_t remaining = 0;
    while (*tail)
        tail = &(*tail)->layout_next;
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        if (structure->ordered)
            continue;
        locate(structure->name);
        if (structure->endpoint_message)
            validate_message_argument(structure->endpoint_message->type, structure->name);
        if (!structure->defined && find_class(structure->name)) {
            for (Function *fn = meo_context->functions; fn; fn = fn->next)
                if (fn->type == structure->type && !fn->result_class_name.text) {
                    locate(fn->name);
                    fail("class '%s' cannot be returned by value from '%s'; a strong local ends with its "
                         "scope. Construct in the caller or return a weak observation of a surviving owner",
                         structure->name.text, fn->name.text);
                }
            if (structure->catch_use.text) {
                locate(structure->catch_use);
                fail("catch type '%s' is not an exception", structure->name.text);
            }
            fail("class '%s' cannot be used as a value. Use an owner or a weak observation",
                 structure->name.text);
        }
        if (!structure->defined)
            fail("unknown value type '%s'", structure->name.text);
        if (structure->native_opaque && structure->value_use.text) {
            locate(structure->value_use);
            fail("opaque C struct '%s' is only usable through C pointer forms and NativeResource",
                 structure->name.text);
        }
        if (structure->native_struct)
            for (StructType *other = meo_context->structs; other != structure; other = other->next)
                if (other->native_struct) {
                    const char *tag = native_tag(structure), *previous = native_tag(other);
                    if (tag && previous && equal(tag, previous))
                        fail("duplicate C struct tag '%s'", tag);
                    if (!tag && !previous && equal(other->native_alias, structure->native_alias))
                        fail("duplicate C typedef '%s'", structure->native_alias);
                }
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
        if (find_class(structure->name) || generic_class_export(structure->name) >= 0 ||
            find_function(structure->name))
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
            if (structure->boundary_record)
                require_record_field(field);
            if (structure->boundary_record && field->type == EMBEDDED) {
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
            if (!field_value_candidate(type) &&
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
        remaining++;
    }
    while (remaining) {
        size_t before = remaining;
        for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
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
            for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
                if (!structure->ordered) {
                    locate(structure->name);
                    fail(structure->boundary_record ? "recursive inline record '%s'" :
                         "recursive inline struct '%s'", structure->name.text);
                }
            }
        }
    }
}

void validate_pending_layouts(void) {
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        if (!structure->ordered) {
            validate_structs();
            break;
        }
    }
}

