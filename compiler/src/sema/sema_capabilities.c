#include "sema_internal.h"

/* Guarded selections yield observations. Keep the original binding intact
   for assignment, lifetime tracking and conditional receiver checks. */
unsigned read_ownership(Expression *e, const Binding *slot) {
    unsigned role = binding_ownership(slot);
    return e->weak_access && role == EXPR_EMBEDDED ? 0 : role;
}

Binding *projection_storage(Expression *e) {
    if (!e || (e->kind != VARIABLE && e->kind != FIELD && e->kind != INDEX)) return NULL;
    Binding *slot = lookup_binding(e);
    if (!read_ownership(e, slot) || slot->runtime_type || slot->closure_owner) return NULL;
    return slot;
}

void require_resource_result_use(Function *function, int transferred) {
    if (function && function->native_result_release.text && !transferred)
        fail("NativeResource result requires an explicit transfer");
}

void require_owned_result_use(Function *function, int constructor) {
    if (function && function->external_owned_result && !constructor)
        fail("owned C pointer result requires a NativeResource constructor");
}

void require_resource_replaceable(Binding *binding) {
    if (resource_borrowed(binding)) fail("cannot replace a weak resource parameter");
}

void require_variable_type(Type type, const char *name) {
    if (type == VOID) fail("variable '%s' cannot have type void", name);
}

void require_nontransfer(Expression *input) {
    if (input && input->kind == TRANSFER)
        fail("transfer is only supported for a native transfer parameter");
}

Expression *set_transfer_context(Expression *input) {
    Expression *previous = meo_context->transfer_expression;
    meo_context->transfer_expression = input;
    return previous;
}

void require_transfer_context(Expression *input) {
    if (meo_context->transfer_expression != input) require_nontransfer(input);
}

void require_buffer_dispatch(Binding *parameter) {
    if (parameter->runtime_type == RT_NATIVE_VIEW)
        fail("borrowed view requires c_reply dispatch");
}

void require_generic_pointer_free(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    if (is_native_pointer(type) || (structure && structure->contains_native_pointer))
        fail("native pointers cannot be used as generic type arguments");
}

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

/* Composition preserves each result path's capability. Calls and indexed
   observations have their own result contract, not their receiver's role. */
unsigned binding_ownership(const Binding *binding) {
    if (!binding || binding->buffer_mode || resource_borrowed(binding)) return 0;
    if (binding->type == EMBEDDED) return EXPR_EMBEDDED;
    if (binding->type == OBJECT || binding->closure_owner) return EXPR_STRONG;
    return 0;
}

unsigned expression_ownership(Expression *e) {
    if (!e) return 0;
    if (e->kind == LAMBDA)
        return e->lambda && (e->lambda->task_body || e->lambda->isolate_body) ? 0 : EXPR_ENVIRONMENT;
    if (e->kind == SWITCH_EXPRESSION) {
        unsigned roles = 0;
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
            roles |= expression_ownership(arm->result);
        return roles;
    }
    if (e->kind == BINARY && equal(e->token.text, "??"))
        return expression_ownership(e->left) | expression_ownership(e->right);
    return e->ownership;
}

void require_callable_store(Expression *value) {
    if (expression_ownership(value) & EXPR_ENVIRONMENT) {
        locate(value->token);
        fail("capturing closure requires a strong local or embedded callable owner");
    }
}

void require_argument_role(Expression *arg, Binding *source, unsigned role) {
    if (!(role & (EXPR_STRONG | EXPR_EMBEDDED))) return;
    if (!source) {
        locate(arg->token);
        fail("strong or embedded argument cannot cross a Meo call boundary; use a compatible weak argument");
    }
    if (role & EXPR_EMBEDDED) {
        locate(arg->token);
        fail("embedded argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
    if (role & EXPR_STRONG) {
        locate(arg->token);
        if (source->runtime_type == RT_NATIVE_RESOURCE)
            fail("strong argument '%s' cannot cross a Meo call boundary; NativeResource does not support local weak aliases",
                 arg->token.text);
        fail("strong argument '%s' cannot cross a Meo call boundary; use a compatible weak argument",
             arg->token.text);
    }
}

void require_argument_ownership(Expression *e) {
    if (!e) return;
    if (e->kind == SWITCH_EXPRESSION) {
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
            require_argument_ownership(arm->result);
        return;
    }
    if (e->kind == BINARY && equal(e->token.text, "??")) {
        require_argument_ownership(e->left);
        require_argument_ownership(e->right);
        return;
    }
    if (e->kind == LAMBDA && (!e->lambda || e->lambda->captures)) require_callable_store(e);
    require_argument_role(e, NULL, expression_ownership(e));
}

void validate_return_ownership(Expression *value) {
    if (expression_ownership(value) & EXPR_ENVIRONMENT)
        fail("capturing closures cannot be returned");
    if (value && value->kind == VARIABLE) {
        Binding *returned = find_local(value->token.text);
        if (returned && returned->closure_owner)
            fail("capturing closure owner '%s' cannot be returned", returned->name);
    }
}

Binding *require_resource_field(Expression *expression) {
    if (!expression || expression->kind != FIELD)
        fail("expected an owning NativeResource field");
    Binding *field = resolve_field(expression);
    if (!field->native_resource_contract.text || field->static_member || !field->declaring_class)
        fail("expected an owning NativeResource field");
    if (!expression->weak_access) {
        Expression *base = expression->left;
        Binding *receiver = object_binding(base);
        if (base->kind != VARIABLE || receiver->type != OBJECT || !receiver->class_type)
            fail("NativeResource field move requires a strong local class receiver");
    }
    return field;
}

void require_transferable_field(Binding *field) {
    if (field->resource_provider)
        fail("cannot transfer dependent resource field '%s' out of its owner", field->name);
}

void require_release_match(Function *source, Function *destination) {
    if (source != destination)
        fail("NativeResource release contracts do not match");
}

/* A moved field must be independent. A call result carries its declared
   release function, which can be unknown until specialization completes. */
Function *transfer_release(Expression *input, const char *local_error) {
    Function *release = NULL;
    if (input->kind == FIELD) {
        Binding *field = require_resource_field(input);
        require_transferable_field(field);
        release = field->native_resource_release;
    } else if (input->kind == VARIABLE) {
        Binding *local = find_local(input->token.text);
        require_resource_transfer(local, local_error);
        release = local->native_resource_release;
    } else if (input->kind == CALL || input->kind == METHOD) {
        Function *callee = input->kind == CALL ? find_function_call(input) : lookup_result_method(input);
        if (callee) release = callee->result_release;
    }
    return release;
}

void check_resource_assignment(Expression *dest, Binding *binding, Expression *input) {
    if (same_resource_place(dest, input))
        fail("cannot transfer a NativeResource to itself");
    Function *release = transfer_release(input, binding->native_resource_contract.text ?
        "NativeResource field assignment requires transfer of a strong local" :
        "NativeResource reassignment requires transfer of a strong NativeResource local");
    if (release && binding->native_resource_release)
        require_release_match(release, binding->native_resource_release);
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
ReferenceRelation weak_reference_relation(Binding *source, Class *expected, int tag) {
    if (!source) return REFERENCE_WRONG_SHAPE;
    if (!source->runtime_type) {
        if (tag || source->list_type) {
            if (same_reference_shape(source->class_type, source->list_type, expected, tag))
                return REFERENCE_MATCH;
        } else if (binding_assignable(source, expected)) {
            return REFERENCE_MATCH;
        }
    }
    if (source->list_type == tag && expected && source->class_type)
        return REFERENCE_WRONG_VIEW;
    return REFERENCE_WRONG_SHAPE;
}

int weak_source_compatible(Binding *source, Class *expected, int tag) {
    return weak_reference_relation(source, expected, tag) == REFERENCE_MATCH;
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
        s->boundary_record ||
        s->callable_type || s->endpoint_message || s->exception_type) return 0;
    for (Binding *field = s->fields; field; field = field->next)
        if (!class_copy_value(field->type, field->list_type, depth + 1)) return 0;
    return 1;
}

/* Bound both compiler traversal and the generated helper call stack.
   A cached subtree still counts against the caller's remaining depth. */
static int class_copy_depth(Class *owner, int depth) {
    if (owner->noncopyable)
        fail("class '%s' is noncopyable", owner->name.text);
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
        source->type != WEAK)
        fail("copy source must be an explicit weak local of class '%s'", owner->name.text);
    if (!s->copy_fallback)
        fail("weak copy requires '?? new %s()' fallback", owner->name.text);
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

/* Traverse every storage edge, including map keys and nested collections.
   A record declaration is checked even when no channel refers to it. Only
   traversal from an endpoint marks records as part of a channel payload. */
static int check_snapshot(Type type, int tag, int channel, int depth) {
    if (depth >= 128)
        fail("channel message nesting is recursive or too deep");
    if (type == EMBEDDED) {
        CollectionShape shape = collection_shape(tag, NULL);
        if (!shape.count || weak_list(tag))
            fail("record fields support only value or embedded collection elements");
        int height = 0;
        for (unsigned i = 0; i < shape.count; ++i) {
            int child = check_snapshot(shape.members[i].type, shape.members[i].child,
                                       channel, depth + 1);
            if (child > height) height = child;
        }
        return height + 1;
    }
    Type base = base_value_type(type);
    if (is_primitive_scalar(base) || base == TEXT) return 1;
    StructType *s = struct_for_type(base);
    if (s && s->enum_type) return 1;
    if (!s || !s->boundary_record) {
        if (!channel || depth)
            fail("record fields support only value or embedded collection elements");
        fail("channel messages require values without references, handles or endpoints");
    }
    if (!channel) return 1;
    if (s->channel_payload < 0 || s->channel_payload > 128 - depth)
        fail("channel message nesting is recursive or too deep");
    if (s->channel_payload) return s->channel_payload;
    s->channel_payload = -1;
    int height = 0;
    for (Binding *field = s->fields; field; field = field->next) {
        locate(field->declaration);
        int child = check_snapshot(field->type, field->list_type, 1, depth + 1);
        if (child > height) height = child;
    }
    return s->channel_payload = height + 1;
}

void require_record_field(Binding *field) {
    locate(field->declaration);
    check_snapshot(field->type, field->list_type, 0, 0);
}

void validate_message_argument(Type type, Token use) {
    StructType *structure = struct_for_type(base_value_type(type));
    if (structure && !structure->ordered) {
        if (!structure->message_use.text)
            structure->message_use = use;
        return;
    }
    locate(use);
    check_snapshot(type, 0, 1, 0);
}

/* Explicit specializations can precede layout. Inferred ones may arrive
   afterwards. Check the same by-value storage in both cases. */
void validate_generic_value_storage(StructType *structure, Token use) {
    if (structure->receive_payload) {
        locate(use);
        fail("ReceiveResult cannot be used as a generic argument; pass a checked payload instead");
    }
    if (!structure->ordered) {
        if (!structure->generic_value_use.text)
            structure->generic_value_use = use;
        return;
    }
    if (structure->boundary_record) {
        locate(use);
        fail("record '%s' cannot be used as a generic type argument", structure->name.text);
    }
    if (structure->contains_native_pointer) {
        locate(use);
        require_generic_pointer_free(structure->type);
    }
}

int task_result_supported(StructType *structure, int isolate) {
    if (!structure)
        return 1;
    if (structure->exception_type || structure->native_opaque || structure->callable_type ||
        structure->boundary_record || structure->endpoint_message || structure->receive_payload ||
        structure->contains_native_pointer || (isolate && structure->native_struct))
        return 0;
    for (Binding *field = structure->fields; field; field = field->next)
        if (field->type == EMBEDDED || field->type == WEAK || is_native_pointer(field->type) ||
            !task_result_supported(struct_for_type(base_value_type(field->type)), isolate))
            return 0;
    return 1;
}

/* Check declarations as well as concrete task bodies discovered after
   generic specialization. Only direct captures can carry endpoints. */
void require_task_result(Type result, int isolate) {
    StructType *structure = struct_for_type(base_value_type(result));
    if (structure && structure->boundary_record)
        fail("record '%s' cannot be a task or isolate result. Use a channel", structure->name.text);
    if (isolate && !isolate_value(result))
        fail("isolate result must be a plain value or string");
    if (!isolate && (is_native_pointer(result) || !task_result_supported(structure, 0)))
        fail("task result must be a value without object references");
}

int isolate_value(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return type != WEAK && type != OBJECT && type != EMBEDDED && !is_native_pointer(type) &&
           (!structure || (!structure->managed && task_result_supported(structure, 1)));
}

/* Closure captures become fields after ordinary classes have been checked.
   Apply the same rule to both, including weak views of nested collections. */
static StructType *find_restricted_record(Type type, int tag, int capture) {
    if (!tag) {
        StructType *layout = struct_for_type(base_value_type(type));
        if (layout && (layout->boundary_record || (capture && layout->contains_native_pointer)))
            return layout;
        return NULL;
    }
    CollectionShape shape = collection_shape(tag, NULL);
    for (unsigned i = 0; i < shape.count; ++i) {
        CollectionMember member = shape.members[i];
        StructType *record = find_restricted_record(member.type, member.child, capture);
        if (record) return record;
    }
    return NULL;
}

StructType *stored_record(Type type, int tag) {
    return find_restricted_record(type, tag, 0);
}

void require_capture(Function *lambda, Binding *local, const Token *use) {
    if (local->exception_value) {
        locate(*use);
        fail("%s cannot capture an exception; copy its fields first",
             lambda->isolate_body ? "isolate" : lambda->task_body ? "async" : "closure");
    }
    if (local->closure_owner) {
        locate(*use);
        fail("cannot capture strong closure owner '%s'; copy it to a callable handle before capture",
             local->name);
    }
    StructType *record = find_restricted_record(local->type, local->list_type, 1);
    if (record && record->boundary_record)
        fail("record '%s' cannot be captured by a closure", record->name.text);
    if (record && !lambda->isolate_body) {
        locate(*use);
        fail("cannot capture C record '%s' containing a native pointer; copy eligible fields first",
             record->name.text);
    }
    StructType *captured = struct_for_type(base_value_type(local->type));
    if (captured && captured->receive_payload) fail("cannot capture ReceiveResult; copy a checked payload first");
    if (lambda->isolate_body && !(captured && captured->endpoint_message) &&
        !isolate_value(local->type))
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
}

static int library_abi_struct_supported(StructType *structure, int direct) {
    if (!structure || !structure->defined || structure->native_struct ||
        structure->native_opaque || structure->exception_type ||
        structure->callable_type || (structure->managed && !direct))
        return 0;
    if (structure->enum_type)
        return 1;
    if (!structure->boundary_record)
        return 0;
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

void require_resource_callee(Function *function) {
    if (!function || !function->native_result_release.text)
        fail("NativeResource transfer requires an internal resource-returning function");
}

void require_resource_result(Function *function) {
    if (!function_resource_eligible(function))
        fail("NativeResource returns require an internal top-level function or concrete class method");
}

void require_resource_parameter(Function *function, int parsing) {
    if (!function_resource_eligible(function) || (parsing && function->type == INVALID))
        fail("resource parameters require an internal function or concrete class method");
}
