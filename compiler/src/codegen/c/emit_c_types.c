#include "emit_c_types.h"
#include "emit_c_lowering.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include <string.h>

static const char *const c_types[] = {
    "invalid", "void", "int64_t", "double", "float", "uint8_t", "VoString",
    "VoMaybeInt64", "VoMaybeFloat64", "VoMaybeFloat32", "VoMaybeBool", "VoMaybeString", "invalid",
    "VoWeakControl *", "VoObject *", "void *", "const char *", "void *", "const void *",
    "int", "size_t", "void *"
};

const char *emit_c_type(Type type) {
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
                                   emit_c_name("vo_field_", field->name), value);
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
    if (list_type == LIST_NATIVE_BUFFER)
        return "NativeBuffer";
    if (list_type == LIST_NATIVE_RESOURCE)
        return "NativeResource";
    if (list_type == LIST_CHILD_PROCESS)
        return "ChildProcess";
    if (list_type == LIST_UTF8_DECODER)
        return "Utf8Decoder";
    if (list_type < 0) {
        MapType *type = map_type(list_type);
        if (type->value == VOID && type->key == WEAK)
            return emit_c_format("Set<weak %s>", type->key_referent_name.text);
        if (type->value == VOID && type->key == EMBEDDED)
            return emit_c_format("Set<embed %s>", type->key_referent_name.text);
        if (type->value == VOID)
            return emit_c_format("Set<%s>", type_name(type->key));
        const char *value = type->value == WEAK || type->value == EMBEDDED ?
                            emit_c_format("%s %s", type->value == WEAK ? "weak" : "embed", type->referent_name.text) :
                            type_name(type->value);
        const char *key = type->key == WEAK || type->key == EMBEDDED ?
                          emit_c_format("%s %s", type->key == WEAK ? "weak" : "embed",
                                 type->key_referent_name.text) : type_name(type->key);
        return emit_c_format("Map<%s, %s>", key, value);
    }
    if (list_type >= LIST_VALUE_BASE)
        return emit_c_format("List<%s>", type_name(list_element_type(list_type)));
    if (list_type)
        return emit_c_format("List<%s %s>", list_type == LIST_WEAK ? "weak" : "embed", class_type->name.text);
    return class_type->name.text;
}

