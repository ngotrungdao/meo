#include "sema_internal.h"
#include <string.h>

static Type integer_conversion_target(const char *name) {
    if (!strncmp(name, "tryTo", 5)) name += 5;
    else if (!strncmp(name, "to", 2)) name += 2;
    else return INVALID;
    if (equal(name, "Int64")) return INTEGER;
    if (equal(name, "Int8")) return TYPE_INT8;
    if (equal(name, "Int16")) return TYPE_INT16;
    if (equal(name, "Int32")) return TYPE_INT32;
    if (equal(name, "UInt8")) return TYPE_UINT8;
    if (equal(name, "UInt16")) return TYPE_UINT16;
    if (equal(name, "UInt32")) return TYPE_UINT32;
    if (equal(name, "UInt64")) return TYPE_UINT64;
    if (equal(name, "Char4")) return CHAR4;
    return INVALID;
}

/* Inference, catch analysis and lowering share the exact storage type.
   INVALID leaves a contextual literal open until lowering. */
Type primitive_method_result(Expression *call, Type source) {
    if (source != INVALID && !is_primitive_scalar(source)) return INVALID;
    const char *name = call->token.text;
    if (equal(name, "toString"))
        return source == INVALID ? TEXT : resolve_default_call(call, source)->result;
    Type target = integer_conversion_target(name);
    if (equal(name, "toFloat64")) target = FLOAT;
    if (equal(name, "toFloat32") || equal(name, "tryToFloat32")) target = FLOAT32;
    if (!target) return INVALID;
    Expression *receiver = call->left;
    if (source == BOOL || (receiver->kind == LITERAL && receiver->token.kind == NAME &&
        (equal(receiver->token.text, "true") || equal(receiver->token.text, "false")))) {
        locate(call->token);
        fail("bool has no numeric conversions");
    }
    if (source == INVALID && has_fractional_literal(receiver)) source = FLOAT;
    if (is_float_type(target) && target == source) {
        locate(call->token);
        fail("conversion '%s' is not defined for %s", name, type_name(source));
    }
    return !strncmp(name, "tryTo", 5) ? nullable_type(target) : target;
}

Type enum_integer_input(Expression *call) {
    const char *name = call->token.text;
    Type type = equal(name, "fromInt64") || equal(name, "tryFromInt64") ? INTEGER :
                equal(name, "fromUInt64") || equal(name, "tryFromUInt64") ? TYPE_UINT64 : INVALID;
    if (type && (call->weak_access || call->type_arguments || !call->arguments ||
                 call->arguments->next || call->arguments->argument_label)) {
        locate(call->token);
        fail("enum conversion '%s' expects one positional %s argument", name, type_name(type));
    }
    return type;
}

Type enum_integer_result(Expression *call) {
    Type target = integer_conversion_target(call->token.text);
    if (target != INTEGER && target != TYPE_UINT64) return INVALID;
    locate(call->token);
    require_conversion_syntax(call);
    return !strncmp(call->token.text, "tryTo", 5) ? nullable_type(target) : target;
}

int callable_may_skip(Expression *call, Binding *binding) {
    return !binding || !binding->closure_owner || call->weak_access;
}

const ResolvedDefaultCall *resolve_default_call(Expression *call, Type receiver) {
    ResolvedDefaultCall *resolved = &call->resolved_default;
    if (resolved->result != INVALID && resolved->receiver == receiver) return resolved;
    Token method = call->token;
    int intrinsic = receiver == TEXT && equal(method.text, "byteLength");
    Function *declaration = intrinsic ? NULL : compiler_default_binding(receiver, method);
    if (!intrinsic && !declaration) {
        locate(method);
        if (receiver != TEXT) fail("missing scalar formatter for %s", type_name(receiver));
        fail("unknown string method '%s'", method.text);
    }
    if (receiver != TEXT && !call->type_arguments && (call->weak_access || call->arguments)) {
        locate(method);
        fail("numeric conversion '%s' uses '.' and takes no arguments", method.text);
    }
    if (call->type_arguments || call->weak_access) {
        locate(method);
        if (call->type_arguments) fail("method '%s' is not generic", method.text);
        fail("string methods use '.' on a non-null string");
    }
    unsigned arity = declaration ? parameter_count(declaration) - 1 : 0;
    unsigned count = 0;
    for (Expression *a = call->arguments; a; a = a->next) {
        if (a->argument_label) {
            locate(method);
            fail("string methods use positional arguments");
        }
        ++count;
    }
    if (count != arity) {
        locate(method);
        fail("string method '%s' expects %u argument(s)", method.text, arity);
    }
    resolved->receiver = receiver;
    resolved->declaration = declaration;
    resolved->result = declaration ? declaration->type : INTEGER;
    return resolved;
}

/* Contextual hints leave literals open and unwrap optional storage.
   Inference needs the full result before any target conversion. */
static Type storage_type(Type type, int exact) {
    return exact ? type : base_value_type(type);
}

static Type method_hint(Expression *e, Function *method, int exact) {
    method = resolve_call_target(e, method, INVALID, NULL, 0);
    return method ? storage_type(method->type, exact) : INVALID;
}

static BuiltinMethod runtime_result(Type result) {
    return (BuiltinMethod){RUNTIME_METHOD, result};
}

/* Resolve names before inference. Argument staging and lifetime checks
   remain specific to the operation. */
static BuiltinMethod runtime_method_result(Expression *e, Binding *receiver) {
    const char *name = e->token.text;
    switch (receiver->runtime_type) {
    case RT_NATIVE_BUFFER: {
        NativeConversion op = resolve_native_conversion(e, receiver->runtime_type, receiver->type);
        if (receiver->buffer_mode && (equal(name, "resize") || equal(name, "runAsync")))
            fail("scoped NativeBuffer cannot use %s", name);
        if (op == NATIVE_BUFFER_READ) return runtime_result(TEXT);
        if (op == NATIVE_BUFFER_WRITE) require_buffer_write(receiver);
        if (equal(name, "runAsync")) return (BuiltinMethod){RUNTIME_WAIT, INTEGER};
        if (equal(name, "resize")) return runtime_result(VOID);
        if (equal(name, "count") || op == NATIVE_BUFFER_WRITE) return runtime_result(INTEGER);
        locate(e->token);
        fail("NativeBuffer supports only count(), resize(), readUtf8(), writeUtf8(), runAsync() and indexed byte access");
        return runtime_result(INVALID);
    }
    case RT_NATIVE_VIEW:
        if (equal(name, "count")) return runtime_result(INTEGER);
        locate(e->token);
        fail("NativeView supports only count() and indexed byte access");
        return runtime_result(INVALID);
    case RT_NATIVE_RESOURCE:
        if (equal(name, "waitReady")) return (BuiltinMethod){RUNTIME_WAIT, INTEGER};
        if (equal(name, "isOpen")) return runtime_result(e->weak_access ? NULL_BOOL : BOOL);
        if (resolve_native_conversion(e, receiver->runtime_type, receiver->type) == NATIVE_BOUNDED_COPY) return runtime_result(e->weak_access ? NULL_TEXT : TEXT);
        if (equal(name, "close")) {
            Function *release = receiver->native_resource_release;
            return runtime_result(release && release->parameters && release->parameters->native_release_nonzero ?
                   NULL_INTEGER : VOID);
        }
        break;
    case RT_NATIVE_CALLBACK:
        if (equal(name, "close")) return runtime_result(VOID);
        if (equal(name, "dispatchAsync")) return (BuiltinMethod){RUNTIME_WAIT, BOOL};
        if (equal(name, "isOpen")) return runtime_result(BOOL);
        break;
    default: {
        ReadyOp *op = ready_operation(NULL, receiver->runtime_type, name);
        if (op) {
            return (BuiltinMethod){ready_waits(op) ? RUNTIME_WAIT : RUNTIME_METHOD,
                op->creates ? INVALID : op->shape == READY_CLOSE ? VOID : INTEGER, op->shape == READY_READ, op};
        }
        break;
    }
    }
    locate(e->token);
    fail("unknown %s method '%s'", runtime_traits(receiver->runtime_type).name, name);
    return runtime_result(INVALID);
}

static BuiltinMethod runtime_method_signature(Expression *e, Binding *receiver) {
    BuiltinMethod method = runtime_method_result(e, receiver);
    require_runtime_arguments(e, receiver, &method);
    return method;
}

/* A method's availability and result are independent of how C stages
   its arguments. Keep storage-dependent restrictions here as well. */
BuiltinMethod builtin_method_signature(Expression *e, Binding *receiver, ReferenceTraits traits) {
    if (traits.kind == REF_RUNTIME)
        return runtime_method_signature(e, receiver);
    if (traits.map && traits.map->stream_value) {
        locate(e->token);
        if (!receiver->static_member || receiver->type != OBJECT)
            fail("TCP stream map operations require a static strong property");
        if (e->left->kind == INDEX) {
            ReadyOp *op = ready_operation(NULL, traits.map->stream_value, e->token.text);
            if (!op || (op->shape != READY_READ && op->shape != READY_WRITE))
                fail("an indexed TCP stream supports only readAsync and writeAsync");
            unsigned count = 0;
            for (Expression *a = e->arguments; a; a = a->next) ++count;
            if (count != 3 && count != 4)
                fail("%s expects a buffer, offset, length and optional timeout", op->name);
            return (BuiltinMethod){RUNTIME_WAIT, INTEGER, op->shape == READY_READ, op};
        }
        if (equal(e->token.text, "replace"))
            fail("TCP stream maps require removal before a new accept");
        if (equal(e->token.text, "insert")) {
            Expression *factory = e->arguments ? e->arguments->next : NULL;
            Binding *listener = factory && factory->kind == METHOD && factory->left->kind == VARIABLE ?
                                find_local(factory->left->token.text) : NULL;
            ReadyOp *op = listener && listener->type == OBJECT && ready_owner(listener->runtime_type) ?
                          ready_operation(NULL, listener->runtime_type, factory->token.text) : NULL;
            if (!op || op->shape != READY_DERIVE || op->creates != traits.map->stream_value ||
                factory->next || factory->weak_access || factory->type_arguments)
                fail("TCP stream map insert requires a key and a direct listener.acceptAsync(...) call");
            require_positional_arguments(factory);
            if (factory->arguments && factory->arguments->next)
                fail("acceptAsync expects at most one positional timeout");
            return (BuiltinMethod){RUNTIME_WAIT, VOID, 0, op};
        }
    }
    enum { LIST = 1, MAP = 2, SET = 4, ALL = LIST | MAP | SET };
    static const struct {
        const char *name;
        unsigned kinds;
        BuiltinMethod method;
    } methods[] = {
        {"count",         ALL,        {COLLECTION_COUNT, INTEGER}},
        {"isEmpty",       ALL,        {COLLECTION_EMPTY, BOOL}},
        {"clear",         ALL,        {COLLECTION_CLEAR, VOID}},
        {"remove",        ALL,        {COLLECTION_REMOVE, BOOL}},
        {"contains",      LIST | SET, {COLLECTION_CONTAINS, BOOL}},
        {"containsKey",   MAP,        {COLLECTION_CONTAINS, BOOL}},
        {"add",           LIST,       {COLLECTION_ADD, VOID}},
        {"add",           SET,        {COLLECTION_ADD, BOOL}},
        {"insert",        MAP,        {COLLECTION_INSERT, VOID}},
        {"replace",       MAP,        {COLLECTION_REPLACE, VOID}},
        {"removeExpired", LIST | MAP, {COLLECTION_PRUNE, INTEGER}},
        {"capacity",      LIST,       {COLLECTION_CAPACITY, INTEGER}},
        {"swapContents",  LIST,       {COLLECTION_SWAP, VOID}},
        {"reserve",       LIST,       {COLLECTION_RESERVE, VOID}},
        {"insertAt",      LIST,       {COLLECTION_INSERT, VOID}},
        {"replaceAt",     LIST,       {COLLECTION_REPLACE, VOID}},
        {"removeAt",      LIST,       {COLLECTION_REMOVE_AT, VOID}},
        {"indexOf",       LIST,       {COLLECTION_INDEX_OF, INTEGER}},
        {"lastIndexOf",   LIST,       {COLLECTION_LAST_INDEX_OF, INTEGER}},
        {"removeAll",     LIST,       {COLLECTION_REMOVE_ALL, INTEGER}},
        {"join",          LIST,       {COLLECTION_JOIN, TEXT}},
        {"union",         SET,        {COLLECTION_UNION, VOID}},
        {"intersection",  SET,        {COLLECTION_INTERSECTION, VOID}},
        {"difference",    SET,        {COLLECTION_DIFFERENCE, VOID}},
    };
    unsigned kind = traits.kind == REF_LIST ? LIST : traits.kind == REF_MAP ? MAP : SET;
    for (size_t i = 0; i < sizeof methods / sizeof *methods; ++i) {
        if (!(methods[i].kinds & kind) || !equal(methods[i].name, e->token.text)) continue;
        BuiltinMethod method = methods[i].method;
        if (method.operation == COLLECTION_PRUNE &&
            !(traits.map ? traits.map->value == WEAK : weak_list(receiver->list_type)))
            break;
        if (method.operation == COLLECTION_REPLACE && traits.map && traits.map->value != EMBEDDED)
            break;
        if (method.operation == COLLECTION_JOIN && receiver->list_type != value_list_type(TEXT))
            fail("join requires List<string>");
        return method;
    }
    locate(e->token);
    fail("unknown %s method '%s'", kind == LIST ? "list" : kind == MAP ? "map" : "set", e->token.text);
    return (BuiltinMethod){0};
}

static Type expression_type(Expression *e, int exact) {
    resolve_final_read(e);
    semantic_cursor(e);
    Binding *local;
    Function *function;
    switch (e->kind) {
    case AWAIT: {
        Binding *task = object_binding(e->left);
        if (!task || !task->class_type) return INVALID;
        Type result = task->class_type->task_result;
        /* A weak or embedded task can already be gone at await entry.
           Its missing result shares the payload's optional slot. */
        if (exact && task->type != OBJECT && result && result != VOID)
            return nullable_type(base_value_type(result));
        return storage_type(result, exact);
    }
    case LITERAL:
        if (exact && e->token.kind == NUMBER)
            return has_fractional_literal(e) ? FLOAT : INTEGER;
        if (exact && (equal(e->token.text, "true") || equal(e->token.text, "false")))
            return BOOL;
        if (e->token.kind == CHARACTER)
            return CHAR4;
        return e->token.kind == STRING || e->token.kind == TEMPLATE ? TEXT : INVALID;
    case NEW_OBJECT:
    case TRANSFER:
        return INVALID;
    case CAST:
        return WEAK;
    case TYPE_TEST:
        return BOOL;
    case INDEX: {
        IndexAccess access = resolve_index(e, 0);
        Type value = access.item.type;
        Type optional = exact && access.map ? nullable_type(value) : INVALID;
        return optional ? optional : storage_type(value, exact);
    }
    case METHOD: {
        Binding *streams = indexed_stream_map(e);
        if (streams) return resolve_builtin_method(e, streams).result;
        if (e->left->kind == VARIABLE && (local = find_local(e->left->token.text))) {
            StructType *endpoint = struct_for_type(local->type);
            if (endpoint && endpoint->endpoint_message)
                return endpoint->receive_result ? endpoint->receive_result : find_struct((Token){NAME, "ChannelStatus"})->type;
            if (local->class_type && local->class_type->channel_message) {
                if (equal(e->token.text, "close"))
                    return find_struct((Token){NAME, "ChannelStatus"})->type;
                for (StructType *s = meo_context->structs; s; s = s->next)
                    if (s->endpoint_message && s->endpoint_message->type == local->class_type->channel_message &&
                        s->sender == equal(e->token.text, "sender"))
                        return s->type;
            }
        }
        if (equal(e->token.text, "create") && e->left->kind == FIELD) {
            Binding *field = resolve_field(e->left);
            if (field->callable_signature && field->type == EMBEDDED)
                return VOID;
        }
        if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type)
                return method_hint(e, resolve_static_method(e, class_type), exact);
            StructType *enumeration = find_struct(e->left->token);
            if (enumeration && enumeration->enum_type) {
                Function *method = resolve_enum_static_method(e, enumeration);
                if (method)
                    return storage_type(method->type, exact);
                if (equal(e->token.text, "count"))
                    return INTEGER;
                if (enum_integer_input(e))
                    return exact && !strncmp(e->token.text, "tryFrom", 7) ?
                           nullable_type(enumeration->type) : enumeration->type;
                fail("enum '%s' has no static method '%s'", enumeration->name.text, e->token.text);
            }
        }
        Type receiver_type = hint(e->left);
        if (is_native_pointer(receiver_type) && resolve_native_conversion(e, RT_NONE, receiver_type))
            return TEXT;
        if (is_native_pointer(receiver_type) &&
            (equal(e->token.text, "copyToBuffer") || equal(e->token.text, "copyFromBuffer")))
            return VOID;
        if (receiver_type == TEXT)
            return storage_type(resolve_default_call(e, TEXT)->result, exact);
        Type primitive = primitive_method_result(e, receiver_type);
        if (primitive) return storage_type(primitive, exact);
        StructType *structure = struct_for_type(receiver_type);
        if (structure && structure->enum_type) {
            if (structure->flags_type && equal(e->token.text, "has"))
                return BOOL;
            if (equal(e->token.text, "name")) return TEXT;
            Type conversion = enum_integer_result(e);
            if (conversion) return storage_type(conversion, exact);
        }
        if (structure)
            return method_hint(e, resolve_struct_method(e, structure), exact);
        Binding *receiver = object_binding(e->left);
        if (receiver->runtime_type || receiver->list_type)
            return resolve_builtin_method(e, receiver).result;
        return method_hint(e, resolve_method(e, receiver), exact);
    }
    case VARIABLE:
        local = find_local(e->token.text);
        if (exact && local) {
            locate(e->token);
            require_value_binding(local);
        }
        return local ? storage_type(flow_read_type(local), exact) : INVALID;
    case FIELD:
        if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type)
                return storage_type(resolve_field(e)->type, exact);
            StructType *enumeration = find_struct(e->left->token);
            EnumMember *member = find_enum_member(enumeration, e->token.text);
            if (member) {
                semantic_observe(MEO_SEMANTIC_ENUM_MEMBER_REFERENCE, &e->token,
                                 enumeration->type, member, NULL);
                require_visible(e->left->token, enumeration->exported);
                return enumeration->type;
            }
            if (enumeration && enumeration->enum_type && equal(e->token.text, "count"))
                return INTEGER;
        }
        Binding *field = resolve_field(e);
        return field->callable_signature ? field->callable_signature->type :
               storage_type(field->type, exact);
    case CALL: {
        StructType *callable = callable_receiver(e, &local);
        if (callable) {
            Type result = callable->callable_result;
            if (result == WEAK)
                return WEAK;
            if (exact && result != VOID && callable_may_skip(e, local)) {
                Type optional = nullable_type(base_value_type(result));
                if (optional) return optional;
            }
            return storage_type(result, exact);
        }
        Token constructor = e->left && e->left->kind == VARIABLE ? e->left->token : e->token;
        StructType *structure = e->specialization ? NULL : find_struct(constructor);
        if (structure) {
            require_constructible(structure);
            require_visible(e->token, structure->exported);
            return structure->type;
        }
        function = resolve_call_target(e, NULL, INVALID, NULL, 0);
        return function ? storage_type(function->type, exact) : INVALID;
    }
    case LOGICAL_NOT:
        return BOOL;
    case NEGATE:
        return exact ? expression_value_type(e->left) : hint(e->left);
    case BINARY: {
        if (e->text_concatenation) return TEXT;
        if (e->coalesce_throw_line)
            return base_value_type(expression_type(e->left, exact));
        if (exact && equal(e->token.text, "??")) {
            Type left = expression_value_type(e->left);
            Type right = expression_value_type(e->right);
            if (is_null_literal(e->right) || has_nullable_storage(right))
                return left;
            return base_value_type(left);
        }
        if (comparison(e->token.text) || short_circuit(e))
            return BOOL;
        Type left = hint(e->left);
        Type operand = left ? left : hint(e->right);
        if (exact && !operand)
            return has_fractional_literal(e) ? FLOAT : INTEGER;
        return operand;
    }
    case SWITCH_EXPRESSION: {
        /* Inference can take a hint from one arm. Presence requires
           agreement from every arm that supplies a value. */
        Type result = INVALID;
        int optional = 0;
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
            if (!arm->result) continue;
            Type item = switch_arm_type(e, arm, exact);
            if (!exact && item && item != VOID) return item;
            if (!item || is_null_literal(arm->result) || has_nullable_storage(item))
                optional = 1;
            if (!result && item != VOID) result = item;
        }
        if (exact && optional && result) {
            Type slot = nullable_type(base_value_type(result));
            if (slot) return slot;
        }
        return result;
    }
    case LAMBDA:
        return INVALID;
    }
    return INVALID;
}

Type hint(Expression *e) {
    return expression_type(e, 0);
}

Type expression_value_type(Expression *e) {
    Type result = expression_type(e, 1);
    if (e->weak_access && (e->kind == FIELD || e->kind == METHOD || e->kind == INDEX)) {
        if (e->kind == FIELD && flow_live_receiver(e->left))
            return result;
        Type optional = nullable_type(result);
        if (optional)
            return optional;
    }
    return result;
}

int has_fractional_literal(Expression *e) {
    if (e->kind == LITERAL)
        return e->token.kind == NUMBER && strpbrk(e->token.text, ".eE") != NULL;
    return (e->left && has_fractional_literal(e->left)) ||
           (e->right && has_fractional_literal(e->right));
}

/* Reading a proven local yields its payload, but comparing or
   coalescing that same local still observes its declared optional slot. */
Type expression_storage_type(Expression *e) {
    if (e->kind == VARIABLE) {
        Binding *b = find_local(e->token.text);
        if (b) return b->type;
    }
    return expression_value_type(e);
}

int optional_slot(Expression *e, Type storage) {
    /* A live receiver proof refines a field read, but the optional
       access still produces a presence bit, including for callables. */
    return has_nullable_storage(storage) ||
           (e->weak_access && storage != WEAK && storage != EMBEDDED && storage != VOID);
}
