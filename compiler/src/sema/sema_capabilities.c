#include "sema_internal.h"

/* These are operation-specific gates on resolved types and bindings.
   Passing one gate does not imply permission to escape or cross an ABI. */
void reject_owner_argument(Token use, const char *name) {
    locate(use);
    fail("owner type '%s' cannot be used as a generic type argument", name);
}

/* Tasks and channels use synthetic classes. Only the iterable source
   constraint admits collection shapes, always through a weak parameter. */
void check_generic_reference(Token use, RuntimeType runtime, Class *leaf, int tag, int iterable) {
    if (runtime || tag) {
        if (runtime || !iterable)
            reject_owner_argument(use, reference_traits(tag, runtime).name);
        return;
    }
    if (leaf && leaf->task_result)
        reject_owner_argument(use, leaf->isolate ? "Isolate" : "Task");
    if (leaf && leaf->channel_message)
        reject_owner_argument(use, "Channel");
}

/* Layout-dependent checks follow once the structure is defined. */
int value_type_candidate(Type type) {
    Type base = base_value_type(type);
    return is_primitive_scalar(base) || base == TEXT || struct_for_type(base) != NULL;
}

void require_value_binding(Binding *binding) {
    if (meo_context->current_struct && !meo_context->current_struct->enum_type && equal(binding->name, "this"))
        fail("struct 'this' cannot escape; use a field or method on it");
    if (binding->type == OBJECT)
        fail("strong owner '%s' can only be used for field access; ownership cannot escape its scope. "
             "Construct in the caller or pass a destination", binding->name);
}

/* A strong closure has callable value storage, but its environment is a
   permanent root. Direct invocation relies on that root staying bound. */
void require_reassignable(Binding *binding) {
    if (binding->type != OBJECT && !binding->closure_owner)
        return;
    if (binding->static_member)
        fail("cannot reassign static strong property '%s'", binding->name);
    fail("cannot reassign strong owner '%s' (declared on line %d); construct a fresh owner in a new scope",
         binding->name, binding->declaration.line);
}

void validate_return_ownership(Expression *value) {
    if (value && value->kind == LAMBDA)
        fail("capturing closures cannot be returned");
    if (value && value->kind == VARIABLE) {
        Binding *returned = find_local(value->token.text);
        if (returned && returned->closure_owner)
            fail("capturing closure owner '%s' cannot be returned", returned->name);
    }
}

void require_resource_transfer(const Binding *source, const char *diagnostic) {
    if (resource_borrowed(source))
        fail("cannot transfer a weak resource parameter");
    if (!resource_owner(source))
        fail("%s", diagnostic);
}

void require_buffer_write(const Binding *buffer) {
    if (buffer->buffer_mode == BUFFER_READ)
        fail("cannot write through a read-only NativeBuffer");
}

/* Mutable collection storage is invariant. Only ordinary class references
   can use a subtype, interface or a proven flow view. */
int weak_source_compatible(Binding *source, Class *expected, int tag) {
    if (source->runtime_type) return 0;
    if (tag || source->list_type)
        return same_reference_shape(source->class_type, source->list_type, expected, tag);
    return binding_assignable(source, expected);
}

/* Automatic class copies follow ownership edges only. The existing struct
   and collection copiers own their own staging and rollback. Check nested
   storage too: a native pointer must not slip through a value wrapper. */
static int class_copy_value(Type type, int tag, unsigned depth) {
    if (depth > 64) return 0;
    if (type == WEAK) return 1;
    if (type == EMBEDDED) {
        if (!tag) return 0; /* collection of owned class instances */
        CollectionShape shape = collection_shape(tag, NULL);
        if (!shape.count) return 0;
        for (unsigned i = 0; i < shape.count; ++i)
            if (!class_copy_value(shape.members[i].type, shape.members[i].child, depth + 1))
                return 0;
        return 1;
    }
    Type base = base_value_type(type);
    if (is_primitive_scalar(base) || base == TEXT) return 1;
    StructType *s = struct_for_type(base);
    if (!s || s->native_struct || s->native_opaque || s->contains_native_pointer ||
        s->callable_type || s->endpoint_message || s->exception_type) return 0;
    for (Binding *field = s->fields; field; field = field->next)
        if (!class_copy_value(field->type, field->list_type, depth + 1)) return 0;
    return 1;
}

/* Bound both compiler traversal and the generated helper call stack.
   A cached subtree still counts against the caller's remaining depth. */
static int class_copy_depth(Class *owner, int depth) {
    if (owner->copy_depth < 0)
        fail("recursive embedded class '%s' cannot be copied", owner->name.text);
    if (depth >= 64 || owner->copy_depth > 64 - depth)
        fail("class copy exceeds 64 levels of embedded objects");
    if (owner->copy_depth) return owner->copy_depth;
    if ((owner->abstract_class && depth == 0) || owner->interface_type ||
        owner->generated_closure || owner->task_result || owner->channel_message)
        fail("class '%s' requires a plain data layout for automatic copying", owner->name.text);
    owner->copy_depth = -1;
    int height = 1;
    if (owner->base) {
        int base_height = class_copy_depth(owner->base, depth + 1);
        if (base_height + 1 > height) height = base_height + 1;
    }
    for (Binding *f = owner->fields; f; f = f->next) {
        if (f->runtime_type || f->callable_signature || f->native_resource_contract.text ||
            (f->type == EMBEDDED && f->class_type && f->class_type->task_result))
            fail("class copy cannot duplicate field '%s.%s'", owner->name.text, f->name);
        if (f->type == EMBEDDED && !f->list_type && f->class_type) {
            int child = 1 + class_copy_depth(f->class_type, depth + 1);
            if (child > height) height = child;
        } else if (!class_copy_value(f->type, f->list_type, 0)) {
            fail("class copy cannot duplicate field '%s.%s'", owner->name.text, f->name);
        }
    }
    return owner->copy_depth = height;
}

Binding *class_copy_source(Statement *s, Class *owner) {
    locate(s->constructor);
    if (!owner || s->list_type || s->runtime_type ||
        reference_class(s->constructor, 0) != owner)
        fail("copy constructor must match the destination class");
    Expression *arg = s->value->arguments;
    if (!arg || arg->next || arg->argument_label)
        fail("copy constructor expects one positional local");
    locate(arg->token);
    Binding *source = arg->kind == VARIABLE && !arg->type_arguments ? find_local(arg->token.text) : NULL;
    if (!source || source->runtime_type || source->list_type ||
        source->class_type != owner || equal(source->name, "this") ||
        (source->type != OBJECT && source->type != WEAK))
        fail("copy source must be a strong local of class '%s' or a weak local with fallback",
             owner->name.text);
    if (source->type == WEAK) {
        if (!s->copy_fallback)
            fail("weak copy requires '?? new %s()' fallback", owner->name.text);
    } else if (s->copy_fallback) {
        fail("copy fallback requires a weak source");
    }
    if (s->copy_fallback) {
        Expression *fallback = s->copy_fallback;
        if (fallback->kind != NEW_OBJECT || fallback->list_type || fallback->runtime_type ||
            fallback->type_arguments ||
            reference_class(fallback->token, 0) != owner)
            fail("weak copy fallback must be 'new %s()'", owner->name.text);
        if (!fallback->arguments && owner->constructor && owner->constructor->parameters)
            fail("weak copy fallback requires a no-argument constructor");
        if (!owner->constructor && fallback->arguments)
            fail("weak copy fallback must be 'new %s()'", owner->name.text);
    }
    class_copy_depth(owner, 0);
    return source;
}

void require_copyable_collection(int tag) {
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

int isolate_value(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return type != WEAK && type != OBJECT && type != EMBEDDED && !is_native_pointer(type) &&
           (!structure || (!structure->managed && task_result_supported(structure, 1)));
}

void require_capture(Function *lambda, Binding *local) {
    StructType *captured = struct_for_type(local->type);
    if (lambda->isolate_body && !(captured && captured->endpoint_message) &&
        (!isolate_value(local->type) || local->exception_value))
        fail("isolate capture '%s' must be a plain value or string", local->name);
    if (local->buffer_mode) fail(local->list_type ? "cannot capture a scoped List" : "cannot capture a scoped NativeBuffer");
    if (resource_borrowed(local)) fail("cannot capture a weak resource parameter");
    if (local->type == OBJECT && local->declaration.line)
        fail("closure cannot capture strong owner '%s'; capture a weak reference and check for expiry "
             "or copy a value. The owner declared on line %d ends with its scope",
             local->name, local->declaration.line);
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
}

static int library_abi_struct_supported(StructType *structure, int direct) {
    if (!structure || !structure->defined || structure->native_struct ||
        structure->native_opaque || structure->exception_type ||
        structure->callable_type || (structure->managed && !direct))
        return 0;
    if (structure->enum_type)
        return 1;
    if (structure->library_depth < 0)
        fail("recursive C export collection through struct '%s' requires a finite view type", structure->name.text);
    if (structure->library_depth)
        return 1;
    if (!structure->fields)
        return 0;
    structure->library_depth = -1;
    int depth = 1;
    for (Binding *field = structure->fields; field; field = field->next) {
        StructType *nested = struct_for_type(field->type);
        if (direct && field->type == TEXT)
            continue;
        if (nullable_scalar(field->type))
            continue;
        int child = 0;
        if (direct && field->type == EMBEDDED && field->list_type) {
            child = validate_export_collection(field->list_type, 0);
        } else if (nested) {
            if (!library_abi_struct_supported(nested, direct))
                return 0;
            child = nested->library_depth;
        } else if (!is_primitive_scalar(field->type)) {
            return 0;
        }
        if (child >= depth)
            depth = child + 1;
    }
    structure->library_depth = depth;
    return 1;
}

void validate_library_abi_type(Type type, const char *role, int direct) {
    StructType *structure = struct_for_type(type);
    if (!structure)
        return;
    if (!library_abi_struct_supported(structure, direct))
        fail("C export %s struct '%s' must be non-empty and contain only %s",
             role, structure->name.text, direct ?
             "supported values, strings, nested structs or owned value collections (no weak references)" :
             "fixed-width numeric, bool, char4, or nested unmanaged struct fields");
}

static int validate_array_element(Type element, int allow_managed) {
    element = base_value_type(element);
    if (!allow_managed && element == TEXT)
        fail("C export c_array_inout does not yet support string elements");
    if (!value_type_candidate(element))
        fail("C export c_array elements must be fixed-width numeric, bool, char4, string, enum, flags, or a supported Meo struct");
    validate_library_abi_type(element, "array element", allow_managed);
    StructType *s = struct_for_type(element);
    return s ? s->library_depth : 0;
}

int validate_export_collection(int tag, int mutable) {
    if (map_or_set_tag(tag)) {
        MapType *map = map_type(tag);
        if (map->key == WEAK || map->key == EMBEDDED)
            fail("C array map keys and set elements must be hashable values");
        int key = validate_array_element(map->key, !mutable);
        int value = 0;
        if (map->value_collection && map->value == EMBEDDED)
            value = validate_export_collection(map->value_collection, mutable);
        else if (map->value != VOID)
            value = validate_array_element(map->value, !mutable);
        return key > value ? key : value;
    } else if (nested_list(tag) && !weak_list(tag)) {
        return validate_export_collection(nested_list_child(tag), mutable);
    } else if (value_list(tag)) {
        return validate_array_element(list_element_type(tag), !mutable);
    } else {
        fail("C array annotations require a List<T> parameter with a value element type or an embedded collection of supported values");
        return 0;
    }
}
