#include "sema_internal.h"
#include <string.h>

Type integer_conversion_target(const char *name) {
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

Type common_list_method(const char *name) {
    if (equal(name, "count") || equal(name, "capacity"))
        return INTEGER;
    if (equal(name, "isEmpty"))
        return BOOL;
    if (equal(name, "clear") || equal(name, "reserve"))
        return VOID;
    return INVALID;
}

static Type method_hint(Expression *e, Function *method) {
    if (method->generic_template)
        method = infer_generic_method(e, method, INVALID, 0);
    return method ? base_value_type(method->type) : INVALID;
}

Type hint(Expression *e) {
    Binding *local;
    Function *function;
    switch (e->kind) {
    case AWAIT: {
        Binding *task = object_binding(e->left);
        return task && task->class_type ? base_value_type(task->class_type->task_result) : INVALID;
    }
    case LITERAL:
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
        int list_type = resolve_list_receiver(e)->list_type;
        if (list_type == LIST_NATIVE_BUFFER || list_type == LIST_NATIVE_VIEW)
            return INTEGER;
        if (list_type < 0)
            return base_value_type(map_type(list_type)->value);
        return list_type >= LIST_VALUE_BASE ? base_value_type(list_element_type(list_type)) :
               weak_list(list_type) ? WEAK : EMBEDDED;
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
                    if (s->endpoint_message == local->class_type->channel_message &&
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
                return method_hint(e, resolve_static_method(e, class_type));
            StructType *enumeration = find_struct(e->left->token);
            if (enumeration && enumeration->enum_type) {
                Function *method = resolve_enum_static_method(e, enumeration);
                if (method)
                    return base_value_type(method->type);
                if (equal(e->token.text, "count"))
                    return INTEGER;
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
            return base_value_type(string_operation(e->token)->result);
        if (is_integer_type(receiver_type) || receiver_type == CHAR4 || receiver_type == FLOAT || receiver_type == FLOAT32 ||
            receiver_type == BOOL || receiver_type == INVALID) {
            if (equal(e->token.text, "toString"))
                return TEXT;
            if (equal(e->token.text, "toFloat64"))
                return FLOAT;
            if (equal(e->token.text, "toFloat32") || equal(e->token.text, "tryToFloat32"))
                return FLOAT32;
            Type target = integer_conversion_target(e->token.text);
            if (target)
                return target;
        }
        StructType *structure = struct_for_type(receiver_type);
        if (structure && structure->enum_type) {
            if (structure->flags_type && equal(e->token.text, "has"))
                return BOOL;
            if (equal(e->token.text, "name") || equal(e->token.text, "toInt64"))
                return equal(e->token.text, "name") ? TEXT : INTEGER;
        }
        if (structure)
            return method_hint(e, resolve_struct_method(e, structure));
        Binding *receiver = object_binding(e->left);
        if (receiver->list_type == LIST_NATIVE_VIEW)
            return equal(e->token.text, "count") ? INTEGER : INVALID;
        if (receiver->list_type == LIST_NATIVE_BUFFER)
            return equal(e->token.text, "count") ? INTEGER :
                   equal(e->token.text, "resize") ? VOID :
                   equal(e->token.text, "writeUtf8") ? INTEGER : INVALID;
        if (receiver->list_type == LIST_UTF8_DECODER)
            return equal(e->token.text, "decode") ? TEXT : VOID;
        if (receiver->list_type == LIST_NATIVE_RESOURCE) {
            if (!receiver->native_resource_release && receiver->native_resource_contract.text)
                receiver->native_resource_release = find_function(receiver->native_resource_contract);
            return equal(e->token.text, "isOpen") ? (e->weak_access ? NULL_BOOL : BOOL) :
                   equal(e->token.text, "copyUtf8Z") ? (e->weak_access ? NULL_TEXT : TEXT) :
                   equal(e->token.text, "close") && receiver->native_resource_release &&
                   receiver->native_resource_release->parameters &&
                   receiver->native_resource_release->parameters->native_release_nonzero ? NULL_INTEGER : VOID;
        }
        if (receiver->list_type == LIST_NATIVE_CALLBACK) {
            if (equal(e->token.text, "close")) return VOID;
            return equal(e->token.text, "dispatchAsync") || equal(e->token.text, "isOpen") ? BOOL : INVALID;
        }
        if (tcp_type(receiver->list_type)) {
            if (equal(e->token.text, "close")) return VOID;
            if (receiver->list_type == LIST_TCP_LISTENER)
                return equal(e->token.text, "localPort") ? INTEGER : INVALID;
            return equal(e->token.text, "readAsync") || equal(e->token.text, "writeAsync") ? INTEGER : INVALID;
        }
        if (receiver->list_type == LIST_CHILD_PROCESS) {
            if (equal(e->token.text, "closeStdin")) return BOOL;
            if (equal(e->token.text, "exitCode")) return NULL_INTEGER;
            if (equal(e->token.text, "wait")) {
                Token name = receiver->class_name;
                name.text = "StreamReady";
                StructType *ready = find_struct(name);
                return ready ? ready->type : INVALID;
            }
            return INTEGER;
        }
        if (receiver->list_type < 0) {
            MapType *map = map_type(receiver->list_type);
            if (map->value == VOID && (equal(e->token.text, "add") || equal(e->token.text, "contains")))
                return BOOL;
            if (equal(e->token.text, "containsKey") || equal(e->token.text, "remove") ||
                equal(e->token.text, "isEmpty"))
                return BOOL;
            if (equal(e->token.text, "count") || equal(e->token.text, "removeExpired"))
                return INTEGER;
            return VOID;
        }
        Type common = receiver->list_type ? common_list_method(e->token.text) : INVALID;
        if (common)
            return common;
        if (weak_list(receiver->list_type) && equal(e->token.text, "removeExpired"))
            return INTEGER;
        if (receiver->list_type == value_list_type(TEXT) && equal(e->token.text, "join"))
            return TEXT;
        if (receiver->list_type && (equal(e->token.text, "contains") || equal(e->token.text, "remove")))
            return BOOL;
        if (receiver->list_type && (equal(e->token.text, "indexOf") || equal(e->token.text, "lastIndexOf") ||
                                    equal(e->token.text, "removeAll")))
            return INTEGER;
        return receiver->list_type ? VOID : method_hint(e, resolve_method(e, receiver));
    }
    case VARIABLE:
        local = find_local(e->token.text);
        return local ? base_value_type(local->type) : INVALID;
    case FIELD:
        if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
            Class *class_type = find_class(e->left->token);
            if (class_type)
                return base_value_type(resolve_field(e)->type);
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
               base_value_type(field->type);
    case CALL: {
        local = e->left && e->left->kind == VARIABLE ?
                find_local(e->left->token.text) : NULL;
        StructType *callable = struct_for_type(local ? local->type :
                                                e->left ? hint(e->left) : INVALID);
        if (callable && callable->callable_type) {
            Type result = callable->callable_result;
            if (result == WEAK)
                return WEAK;
            return result != VOID && (!local || !local->closure_owner || e->weak_access) ?
                   nullable_type(result) : base_value_type(result);
        }
        StructType *structure = e->specialization ? NULL : find_struct(e->token);
        if (structure) {
            if (structure->native_opaque)
                fail("opaque C struct '%s' cannot be constructed", structure->name.text);
            require_visible(e->token, structure->exported);
            return structure->type;
        }
        function = find_function_call(e);
        if (!function)
            function = infer_generic_call(e, INVALID, 0);
        return function ? base_value_type(function->type) : INVALID;
    }
    case NEGATE:
        return hint(e->left);
    case BINARY: {
        if (comparison(e->token.text) || equal(e->token.text, "&&") || equal(e->token.text, "||"))
            return BOOL;
        Type left = hint(e->left);
        return left ? left : hint(e->right);
    }
    case SWITCH_EXPRESSION:
        for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next) {
            Type result = arm->result ? hint(arm->result) : INVALID;
            if (result)
                return result;
        }
        return INVALID;
    case LAMBDA:
        return INVALID;
    }
    return INVALID;
}

int has_fractional_literal(Expression *e) {
    if (e->kind == LITERAL)
        return e->token.kind == NUMBER && strpbrk(e->token.text, ".eE") != NULL;
    return (e->left && has_fractional_literal(e->left)) ||
           (e->right && has_fractional_literal(e->right));
}

