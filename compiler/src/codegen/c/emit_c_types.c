#include "emit_c_types.h"
#include "emit_c_lowering.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include <string.h>

static const char *const c_types[] = {
    "invalid", "void", "int64_t", "int8_t", "int16_t", "int32_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "double", "float", "uint8_t", "VoString",
    "VoMaybeInt64", "VoMaybeInt8", "VoMaybeInt16", "VoMaybeInt32", "VoMaybeUInt8", "VoMaybeUInt16", "VoMaybeUInt32", "VoMaybeUInt64",
    "VoMaybeFloat64", "VoMaybeFloat32", "VoMaybeBool", "VoMaybeString", "uint32_t", "VoMaybeChar4", "invalid",
    "VoWeakControl *", "VoObject *", "void *", "const char *", "void *", "const void *",
    "int (*)(void *, int64_t)", "void (*)(void *)",
    "int", "size_t", "long", "unsigned long", "ptrdiff_t", "intptr_t", "uintptr_t",
    "char", "signed char", "unsigned char", "short", "unsigned short", "unsigned int",
    "long long", "unsigned long long", "intmax_t", "uintmax_t", "void *", "const void *",
    "uint8_t *", "const uint8_t *", "int32_t *", "const int32_t *",
    "int64_t *", "const int64_t *", "int8_t *", "const int8_t *",
    "int16_t *", "const int16_t *", "uint16_t *", "const uint16_t *",
    "uint32_t *", "const uint32_t *", "uint64_t *", "const uint64_t *",
    "double *", "const double *", "float *", "const float *",
    "uint32_t *", "const uint32_t *", "_Bool *", "const _Bool *"
};
_Static_assert(sizeof(c_types) / sizeof(*c_types) == NATIVE_C_ARRAY_BASE,
               "c_types must match the built-in type IDs");

const char *emit_c_native_transfer_literal(const Binding *parameter) {
    unsigned long long magnitude = (unsigned long long)parameter->native_take_magnitude;
    if (!parameter->native_take_negative)
        return emit_c_format("UINT64_C(%llu)", magnitude);
    if (parameter->native_take_magnitude == (uint64_t)INT64_MAX + 1)
        return "(-INT64_C(9223372036854775807) - INT64_C(1))";
    return emit_c_format("(-INT64_C(%llu))", magnitude);
}

static uint32_t character_literal_value(const char *text) {
    const unsigned char *cursor = (const unsigned char *)text + 1;
    if (*cursor == '\\') {
        switch (*++cursor) {
        case 'n': return 0x0a;
        case 'r': return 0x0d;
        case 't': return 0x09;
        case '\\': return 0x5c;
        case '\'': return 0x27;
        default: fail("internal error: invalid character escape");
        }
    }
    uint32_t value = *cursor++;
    if (value >= 0xc2 && value <= 0xdf) {
        value &= 0x1f;
        value = (value << 6) | (*cursor++ & 0x3f);
    } else if (value >= 0xe0 && value <= 0xef) {
        value &= 0x0f;
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
    } else if (value >= 0xf0) {
        value &= 0x07;
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
    }
    return value;
}

const char *emit_c_character_literal(const char *text) {
    return emit_c_format("UINT32_C(0x%08x)", (unsigned)character_literal_value(text));
}

int64_t emit_c_integer_min(Type type) {
    static const int64_t limits[] = {INT64_MIN, INT8_MIN, INT16_MIN, INT32_MIN, 0, 0, 0};
    if (type < INTEGER || type >= TYPE_UINT64)
        fail("internal error: integer bounds require an int64-representable type");
    return limits[type - INTEGER];
}

int64_t emit_c_integer_max(Type type) {
    static const int64_t limits[] = {INT64_MAX, INT8_MAX, INT16_MAX, INT32_MAX,
                                     UINT8_MAX, UINT16_MAX, UINT32_MAX};
    if (type < INTEGER || type >= TYPE_UINT64)
        fail("internal error: integer bounds require an int64-representable type");
    return limits[type - INTEGER];
}

int emit_c_native_field_unsigned(Type type) {
    return type == C_SIZE_T || type == C_UNSIGNED_LONG || type == C_UINTPTR_T ||
           type == C_UNSIGNED_CHAR || type == C_UNSIGNED_SHORT || type == C_UNSIGNED_INT ||
           type == C_UNSIGNED_LONG_LONG || type == C_UINTMAX_T;
}

const char *emit_c_native_field_read(Type type, const char *code) {
    const char *helper =
        type == C_INT ? "vo_native_int_result" :
        type == C_SIZE_T ? "vo_native_size_result" :
        type == C_LONG ? "vo_native_long_result" :
        type == C_UNSIGNED_LONG ? "vo_native_ulong_result" :
        type == C_PTRDIFF_T ? "vo_native_ptrdiff_result" :
        type == C_INTPTR_T ? "vo_native_intptr_result" :
        type == C_UINTPTR_T ? "vo_native_uintptr_result" :
        type == C_CHAR ? "vo_native_char_result" :
        type == C_SIGNED_CHAR ? "vo_native_schar_result" :
        type == C_UNSIGNED_CHAR ? "vo_native_uchar_result" :
        type == C_SHORT ? "vo_native_short_result" :
        type == C_UNSIGNED_SHORT ? "vo_native_ushort_result" :
        type == C_UNSIGNED_INT ? "vo_native_uint_result" :
        type == C_LONG_LONG ? "vo_native_llong_result" :
        type == C_UNSIGNED_LONG_LONG ? "vo_native_ullong_result" :
        type == C_INTMAX_T ? "vo_native_intmax_result" :
        type == C_UINTMAX_T ? "vo_native_uintmax_result" : NULL;
    if (!helper)
        fail("internal error: invalid native C integer field type");
    return emit_c_format("%s(%s)", helper, code);
}

const char *emit_c_native_field_write(Type type, const char *code, int signed_value) {
    const char *helper =
        type == C_INT ? "vo_native_int_field" :
        type == C_SIZE_T ? (signed_value ? "vo_native_size_signed_arg" : "vo_native_size_arg") :
        type == C_LONG ? "vo_native_long_arg" :
        type == C_UNSIGNED_LONG ? (signed_value ? "vo_native_ulong_signed_arg" : "vo_native_ulong_arg") :
        type == C_PTRDIFF_T ? "vo_native_ptrdiff_arg" :
        type == C_INTPTR_T ? "vo_native_intptr_arg" :
        type == C_UINTPTR_T ? (signed_value ? "vo_native_uintptr_signed_arg" : "vo_native_uintptr_arg") :
        type == C_CHAR ? "vo_native_char_arg" :
        type == C_SIGNED_CHAR ? "vo_native_schar_arg" :
        type == C_UNSIGNED_CHAR ? (signed_value ? "vo_native_uchar_signed_arg" : "vo_native_uchar_arg") :
        type == C_SHORT ? "vo_native_short_arg" :
        type == C_UNSIGNED_SHORT ? (signed_value ? "vo_native_ushort_signed_arg" : "vo_native_ushort_arg") :
        type == C_UNSIGNED_INT ? (signed_value ? "vo_native_uint_signed_arg" : "vo_native_uint_arg") :
        type == C_LONG_LONG ? "vo_native_llong_arg" :
        type == C_UNSIGNED_LONG_LONG ? (signed_value ? "vo_native_ullong_signed_arg" : "vo_native_ullong_arg") :
        type == C_INTMAX_T ? "vo_native_intmax_arg" :
        type == C_UINTMAX_T ? (signed_value ? "vo_native_uintmax_signed_arg" : "vo_native_uintmax_arg") : NULL;
    if (!helper)
        fail("internal error: invalid native C integer field type");
    return emit_c_format("%s(%s)", helper, code);
}

const char *emit_c_type(Type type) {
    if (type >= NATIVE_C_ARRAY_BASE && type < FIRST_STRUCT)
        return emit_c_format("%s%s *", (type - NATIVE_C_ARRAY_BASE) % 2 ? "const " : "",
                             emit_c_type(native_array_element(type)));
    if (type <= -FIRST_STRUCT && has_nullable_storage(type)) {
        StructType *structure = struct_for_type(-type);
        if (structure->exception_type || structure->callable_type)
            fail("type '%s' cannot be marked nullable", structure->name.text);
        return emit_c_format("vo_nullable_%s_%s", structure->enum_type ? "enum" : "struct",
                             emit_c_symbol("", structure->name));
    }
    StructType *structure = struct_for_type(type);
    if (structure && structure->enum_type)
        return emit_c_symbol("vo_enum_", structure->name);
    return structure ? emit_c_symbol("vo_struct_", structure->name) : c_types[type];
}

const char *emit_c_enum_backing_type(int backing) {
    static const char *types[] = {
        "int8_t", "int16_t", "int32_t", "int64_t",
        "uint8_t", "uint16_t", "uint32_t", "uint64_t"
    };
    return types[backing];
}

int emit_c_enum_backing_unsigned(int backing) {
    return backing >= ENUM_U8;
}

const char *emit_c_enum_integer_literal(StructType *enumeration, uint64_t value) {
    if (emit_c_enum_backing_unsigned(enumeration->enum_backing))
        return emit_c_format("UINT64_C(0x%016llx)", (unsigned long long)value);
    int64_t signed_value = (int64_t)value;
    return signed_value == INT64_MIN ? "INT64_MIN" :
           emit_c_format("INT64_C(%lld)", (long long)signed_value);
}

const char *emit_c_enum_member(StructType *enumeration, EnumMember *member) {
    return emit_c_format("((%s)%s)", emit_c_type(enumeration->type),
                         emit_c_enum_integer_literal(enumeration, member->value));
}

static const char *enum_default_code(Type type) {
    StructType *enumeration = struct_for_type(base_value_type(type));
    if (!enumeration || !enumeration->enum_type || !enumeration->enum_members)
        fail("missing enum default value");
    if (enumeration->flags_type)
        return emit_c_enum_member(enumeration, enumeration->flags_none);
    return emit_c_enum_member(enumeration, enumeration->enum_members);
}

const char *emit_c_struct_default(StructType *structure) {
    const char *fields = "";
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *value = emit_c_value_default(field->type);
        if (value)
            fields = emit_c_format("%s%s.%s = %s", fields, *fields ? ", " : "",
                                   emit_c_field_name(field), value);
    }
    return emit_c_format("(%s){%s}", emit_c_type(structure->type), *fields ? fields : "0");
}

const char *emit_c_value_default(Type type) {
    if (type <= -FIRST_STRUCT)
        return NULL;
    StructType *structure = struct_for_type(type);
    if (!structure)
        return NULL;
    return structure->enum_type ? enum_default_code(type) : emit_c_struct_default(structure);
}

const char *emit_c_enum_valid_expression(StructType *enumeration, const char *value) {
    if (enumeration->flags_type)
        return emit_c_format("((%s) >= 0 && (((uint64_t)(%s) & ~%s) == 0))",
                             value, value, emit_c_enum_integer_literal(enumeration, enumeration->flags_mask));
    const char *valid = "0";
    for (EnumMember *member = enumeration->enum_members; member; member = member->next)
        valid = emit_c_format("(%s || (%s == %s))", valid, value,
                              emit_c_enum_integer_literal(enumeration, member->value));
    return valid;
}

void emit_c_enum_type(FILE *output, StructType *enumeration) {
    const char *type = emit_c_symbol("vo_enum_", enumeration->name);
    fprintf(output, "typedef %s %s;\n", emit_c_enum_backing_type(enumeration->enum_backing), type);
    if (has_nullable_storage(-enumeration->type))
        fprintf(output, "typedef struct { uint8_t present; %s value; } vo_nullable_enum_%s;\n",
                type, emit_c_symbol("", enumeration->name));
    fprintf(output, "static const struct { const char *name; %s value; } %s[] = {\n",
            type, emit_c_symbol("vo_enum_members_", enumeration->name));
    for (EnumMember *member = enumeration->enum_members; member; member = member->next) {
        fprintf(output, "    {%s, %s}%s\n",
                emit_c_quoted_text(member->name.text, member->name.text + strlen(member->name.text)),
                emit_c_enum_member(enumeration, member), member->next ? "," : "");
    }
    fprintf(output, "};\nstatic const size_t %s_count = sizeof(%s) / sizeof(%s[0]);\n\n",
            emit_c_symbol("vo_enum_members_", enumeration->name),
            emit_c_symbol("vo_enum_members_", enumeration->name),
            emit_c_symbol("vo_enum_members_", enumeration->name));
}


const char *emit_c_lowering_reference_type_name(Class *class_type, int list_type) {
    if (list_type == LIST_NATIVE_VIEW)
        return "NativeView";
    if (list_type == LIST_NATIVE_BUFFER)
        return "NativeBuffer";
    if (list_type == LIST_NATIVE_RESOURCE)
        return "NativeResource";
    if (list_type == LIST_NATIVE_CALLBACK)
        return "NativeCallback";
    if (list_type == LIST_TCP_LISTENER)
        return "TcpListener";
    if (list_type == LIST_TCP_STREAM)
        return "TcpStream";
    if (list_type == LIST_CHILD_PROCESS)
        return "ChildProcess";
    if (list_type == LIST_UTF8_DECODER)
        return "Utf8Decoder";
    if (list_type < 0) {
        MapType *type = map_type(list_type);
        const char *key = type->key == WEAK || type->key == EMBEDDED ?
                          emit_c_format("%s %s", type->key == WEAK ? "weak" : "embed",
                              emit_c_lowering_reference_type_name(type->key_referent, type->key_collection)) :
                          type_name(type->key);
        if (type->value == VOID)
            return emit_c_format("Set<%s>", key);
        const char *value = type->value == WEAK || type->value == EMBEDDED ?
                            emit_c_format("%s %s", type->value == WEAK ? "weak" : "embed",
                                emit_c_lowering_reference_type_name(type->referent, type->value_collection)) :
                            type_name(type->value);
        return emit_c_format("Map<%s, %s>", key, value);
    }
    if (nested_list(list_type))
        return emit_c_format("List<%s %s>", weak_list(list_type) ? "weak" : "embed",
                             emit_c_lowering_reference_type_name(class_type, nested_list_child(list_type)));
    if (list_type >= LIST_VALUE_BASE)
        return emit_c_format("List<%s>", type_name(list_element_type(list_type)));
    if (list_type)
        return emit_c_format("List<%s %s>", list_type == LIST_WEAK ? "weak" : "embed", class_type->name.text);
    return class_type->name.text;
}

