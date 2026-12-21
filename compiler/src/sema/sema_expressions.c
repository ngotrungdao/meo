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
    if (equal(name, "toString")) return TEXT;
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

int callable_may_skip(Expression *call, Binding *binding) {
    return !binding || !binding->closure_owner || call->weak_access;
}

const StringOperation *string_operation(Token method) {
    static const StringOperation operations[] = {
        {"contains", "vo_string_contains", BOOL, {TEXT}},
        {"containsAny", "vo_string_contains_any", BOOL, {TEXT}},
        {"containsRune", "vo_string_contains_rune", BOOL, {INTEGER}},
        {"indexOf", "vo_string_index_of", INTEGER, {TEXT}},
        {"lastIndexOf", "vo_string_last_index_of", INTEGER, {TEXT}},
        {"slice", "vo_string_slice", TEXT, {INTEGER, INTEGER}},
        {"count", "vo_string_count", INTEGER, {TEXT}},
        {"startsWith", "vo_string_starts_with", BOOL, {TEXT}},
        {"endsWith", "vo_string_ends_with", BOOL, {TEXT}},
        {"trimPrefix", "vo_string_trim_prefix", TEXT, {TEXT}},
        {"trimSuffix", "vo_string_trim_suffix", TEXT, {TEXT}},
        {"byteLength", "vo_string_byte_length", INTEGER, {0}},
        {"codePointCount", "vo_string_code_point_count", INTEGER, {0}},
        {"tryParseInt64", "vo_string_try_parse_int64", NULL_INTEGER, {0}},
        {"parseInt64", "vo_string_try_parse_int64", INTEGER, {0}},
        {"tryParseInt8", "vo_string_try_parse_int64", NULL_INT8, {0}},
        {"parseInt8", "vo_string_try_parse_int64", TYPE_INT8, {0}},
        {"tryParseInt16", "vo_string_try_parse_int64", NULL_INT16, {0}},
        {"parseInt16", "vo_string_try_parse_int64", TYPE_INT16, {0}},
        {"tryParseInt32", "vo_string_try_parse_int64", NULL_INT32, {0}},
        {"parseInt32", "vo_string_try_parse_int64", TYPE_INT32, {0}},
        {"tryParseUInt8", "vo_string_try_parse_int64", NULL_UINT8, {0}},
        {"parseUInt8", "vo_string_try_parse_int64", TYPE_UINT8, {0}},
        {"tryParseUInt16", "vo_string_try_parse_int64", NULL_UINT16, {0}},
        {"parseUInt16", "vo_string_try_parse_int64", TYPE_UINT16, {0}},
        {"tryParseUInt32", "vo_string_try_parse_int64", NULL_UINT32, {0}},
        {"parseUInt32", "vo_string_try_parse_int64", TYPE_UINT32, {0}},
        {"tryParseUInt64", "vo_string_try_parse_uint64", NULL_UINT64, {0}},
        {"parseUInt64", "vo_string_try_parse_uint64", TYPE_UINT64, {0}},
        {"tryParseFloat32", "vo_string_try_parse_float32", NULL_FLOAT32, {0}},
        {"parseFloat32", "vo_string_try_parse_float32", FLOAT32, {0}},
        {"tryParseFloat64", "vo_string_try_parse_float64", NULL_FLOAT, {0}},
        {"parseFloat64", "vo_string_try_parse_float64", FLOAT, {0}},
        {"tryParseBool", "vo_string_try_parse_bool", NULL_BOOL, {0}},
        {"parseBool", "vo_string_try_parse_bool", BOOL, {0}},
        {"tryParseChar4", "vo_string_try_parse_char4", NULL_CHAR4, {0}},
        {"parseChar4", "vo_string_try_parse_char4", CHAR4, {0}},
        {"trim", "vo_string_trim", TEXT, {0}},
        {"trimSpace", "vo_string_trim", TEXT, {0}},
        {"trimChars", "vo_string_trim_chars", TEXT, {TEXT}},
        {"trimLeft", "vo_string_trim_left", TEXT, {TEXT}},
        {"trimRight", "vo_string_trim_right", TEXT, {TEXT}},
        {"replace", "vo_string_replace_matches", TEXT, {TEXT, TEXT, INTEGER}},
        {"replaceAll", "vo_string_replace_all", TEXT, {TEXT, TEXT}},
        {"repeat", "vo_string_repeat", TEXT, {INTEGER}},
        {"toLower", "vo_string_to_lower", TEXT, {0}},
        {"toUpper", "vo_string_to_upper", TEXT, {0}},
        {"toTitle", "vo_string_to_title", TEXT, {0}},
        {"equalFold", "vo_string_equal_fold", BOOL, {TEXT}},
        {"compare", "vo_string_compare", INTEGER, {TEXT}}
    };
    for (size_t i = 0; i < sizeof operations / sizeof operations[0]; ++i)
        if (equal(method.text, operations[i].name))
            return &operations[i];
    locate(method);
    fail("unknown string method '%s'", method.text);
    return NULL;
}

void require_value_binding(Binding *binding) {
    if (current_struct && !current_struct->enum_type && equal(binding->name, "this"))
        fail("struct 'this' cannot escape; use a field or method on it");
    if (binding->type == OBJECT)
        fail("strong owner '%s' can only be used for field access", binding->name);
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
static BuiltinMethod runtime_method_signature(Expression *e, Binding *receiver) {
    const char *name = e->token.text;
    switch (receiver->runtime_type) {
    case RT_NATIVE_BUFFER:
        if (equal(name, "runAsync")) return (BuiltinMethod){RUNTIME_WAIT, INTEGER};
        if (equal(name, "resize")) return runtime_result(VOID);
        if (equal(name, "count") || equal(name, "writeUtf8")) return runtime_result(INTEGER);
        locate(e->token);
        fail("NativeBuffer supports only count(), resize(), writeUtf8(), runAsync() and indexed byte access");
        return runtime_result(INVALID);
    case RT_NATIVE_VIEW:
        if (equal(name, "count")) return runtime_result(INTEGER);
        locate(e->token);
        fail("NativeView supports only count() and indexed byte access");
        return runtime_result(INVALID);
    case RT_UTF8_DECODER:
        if (equal(name, "decode")) return runtime_result(TEXT);
        if (equal(name, "finish")) return runtime_result(VOID);
        break;
    case RT_NATIVE_RESOURCE:
        if (equal(name, "isOpen")) return runtime_result(e->weak_access ? NULL_BOOL : BOOL);
        if (equal(name, "copyUtf8Z")) return runtime_result(e->weak_access ? NULL_TEXT : TEXT);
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
    case RT_TCP_LISTENER:
        if (equal(name, "localPort")) return runtime_result(INTEGER);
        if (equal(name, "acceptAsync")) return (BuiltinMethod){RUNTIME_WAIT, INVALID}; /* TcpStream initializer only. */
        if (equal(name, "close")) return runtime_result(VOID);
        break;
    case RT_TCP_STREAM:
        if (equal(name, "readAsync") || equal(name, "writeAsync"))
            return (BuiltinMethod){RUNTIME_WAIT, INTEGER};
        if (equal(name, "close")) return runtime_result(VOID);
        break;
    case RT_CHILD_PROCESS:
        if (equal(name, "closeStdin")) return runtime_result(BOOL);
        if (equal(name, "exitCode")) return runtime_result(NULL_INTEGER);
        if (equal(name, "wait")) {
            Token ready = receiver->class_name;
            ready.text = "StreamReady";
            StructType *type = find_struct(ready);
            return runtime_result(type && type->flags_type ? type->type : INVALID);
        }
        if (equal(name, "readStdout") || equal(name, "readStderr") || equal(name, "writeStdin"))
            return runtime_result(INTEGER);
        break;
    default:
        fail("expected a runtime receiver");
    }
    locate(e->token);
    fail("unknown %s method '%s'", runtime_traits(receiver->runtime_type).name, name);
    return runtime_result(INVALID);
}

/* A method's availability and result are independent of how C stages
   its arguments. Keep storage-dependent restrictions here as well. */
BuiltinMethod builtin_method_signature(Expression *e, Binding *receiver, ReferenceTraits traits) {
    if (traits.kind == REF_RUNTIME)
        return runtime_method_signature(e, receiver);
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
    Binding *local;
    Function *function;
    switch (e->kind) {
    case AWAIT: {
        Binding *task = object_binding(e->left);
        return task && task->class_type ? storage_type(task->class_type->task_result, exact) : INVALID;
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
        if (e->left->kind == VARIABLE && (local = find_local(e->left->token.text))) {
            StructType *endpoint = struct_for_type(local->type);
            if (endpoint && endpoint->endpoint_message)
                return find_struct((Token){NAME, "ChannelStatus"})->type;
            if (local->class_type && local->class_type->channel_message) {
                if (equal(e->token.text, "close"))
                    return find_struct((Token){NAME, "ChannelStatus"})->type;
                for (StructType *s = structs; s; s = s->next)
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
                if (exact && equal(e->token.text, "tryFromInt64"))
                    return nullable_type(enumeration->type);
                if (equal(e->token.text, "fromInt64") ||
                    equal(e->token.text, "tryFromInt64"))
                    return enumeration->type;
                fail("enum '%s' has no static method '%s'", enumeration->name.text, e->token.text);
            }
        }
        Type receiver_type = hint(e->left);
        if (is_native_pointer(receiver_type) && equal(e->token.text, "copyUtf8Z"))
            return TEXT;
        if (is_native_pointer(receiver_type) &&
            (equal(e->token.text, "copyToBuffer") || equal(e->token.text, "copyFromBuffer")))
            return VOID;
        if (receiver_type == TEXT)
            return storage_type(string_operation(e->token)->result, exact);
        Type primitive = primitive_method_result(e, receiver_type);
        if (primitive) return storage_type(primitive, exact);
        StructType *structure = struct_for_type(receiver_type);
        if (structure && structure->enum_type) {
            if (structure->flags_type && equal(e->token.text, "has"))
                return BOOL;
            if (equal(e->token.text, "name") || equal(e->token.text, "toInt64"))
                return equal(e->token.text, "name") ? TEXT : INTEGER;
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
        return local ? storage_type(local->type, exact && !flow_present(local)) : INVALID;
    case FIELD:
        if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type)
                return storage_type(resolve_field(e)->type, exact);
            StructType *enumeration = find_struct(e->left->token);
            if (find_enum_member(enumeration, e->token.text)) {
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
        if (!structure && !local && !e->specialization)
            structure = infer_struct_constructor(e, INVALID, 0);
        if (structure) {
            if (structure->native_opaque)
                fail("opaque C struct '%s' cannot be constructed", structure->name.text);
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
    case SWITCH_EXPRESSION:
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
            if (!arm->result)
                continue;
            Type result = switch_arm_type(e, arm, exact);
            if (result && result != VOID)
                return result;
        }
        return INVALID;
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

