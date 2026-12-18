#include "sema_internal.h"
#include <string.h>

MapType *map_types;

int intern_map_type(Token declaration, Type key, Type value, Token key_referent, Token referent) {
    if (key == WEAK && ((value == VOID && (vo4_disabled_features & VO4_DISABLE_WEAK_SETS)) ||
                        (value != VOID && (vo4_disabled_features & VO4_DISABLE_WEAK_MAP_KEYS)))) {
        locate(declaration);
        fail("%s are disabled by compiler option", value == VOID ? "weak sets" : "weak map keys");
    }
    for (MapType *type = map_types; type; type = type->next)
        if (type->key == key && type->value == value &&
            (key != WEAK && key != EMBEDDED ||
             same_collection_referent(type->key_referent_name, key_referent)) &&
            (value != WEAK && value != EMBEDDED ||
             same_collection_referent(type->referent_name, referent)))
            return type->id;
    MapType *type = allocate(sizeof(*type));
    *type = (MapType){.id = map_types ? map_types->id - 1 : -1, .key = key, .value = value,
                      .declaration = declaration, .key_referent_name = key_referent,
                      .referent_name = referent, .next = map_types};
    map_types = type;
    return type->id;
}

MapType *map_type(int id) {
    for (MapType *type = map_types; type; type = type->next)
        if (type->id == id)
            return type;
    return NULL;
}

int map_key_supported(Type type) {
    if (has_nullable_storage(type))
        return map_key_supported(base_value_type(type));
    if (is_integer_type(type) || type == CHAR4 || type == BOOL || type == TEXT)
        return 1;
    StructType *structure = struct_for_type(type);
    if (!structure || structure->callable_type || structure->exception_type)
        return 0;
    for (Binding *field = structure->fields; field; field = field->next)
        if (!map_key_supported(field->type))
            return 0;
    return 1;
}
static const char *const vo_types[] = {
    "invalid", "void", "int64", "int8", "int16", "int32", "uint8", "uint16", "uint32", "uint64",
    "float64", "float32", "bool", "string",
    "int64?", "int8?", "int16?", "int32?", "uint8?", "uint16?", "uint32?", "uint64?",
    "float64?", "float32?", "bool?", "string?", "char4", "char4?", "object", "weak reference",
    "embedded object", "NativePtr", "cstring", "nativebuffer", "const nativebuffer",
    "c_int", "c_size_t", "c_long", "c_unsigned_long", "c_ptrdiff_t", "c_intptr_t", "c_uintptr_t",
    "c_char", "c_signed_char", "c_unsigned_char", "c_short", "c_unsigned_short", "c_unsigned_int",
    "c_long_long", "c_unsigned_long_long", "c_intmax_t", "c_uintmax_t",
    "nativeresource", "NativeConstPtr", "c_inout uint8[]", "c_in uint8[]",
    "c_inout int32[]", "c_in int32[]",
    "c_inout int64[]", "c_in int64[]", "c_inout int8[]", "c_in int8[]",
    "c_inout int16[]", "c_in int16[]", "c_inout uint16[]", "c_in uint16[]",
    "c_inout uint32[]", "c_in uint32[]", "c_inout uint64[]", "c_in uint64[]",
    "c_inout float64[]", "c_in float64[]", "c_inout float32[]", "c_in float32[]",
    "c_inout char4[]", "c_in char4[]", "c_inout bool[]", "c_in bool[]"
};

StructType *find_struct(Token name) {
    if (name.generic_type)
        return generic_struct_export(name) < 0 ? NULL : intern_generic_struct(name.generic_type);
    for (StructType *structure = structs; structure; structure = structure->next)
        if ((structure->module == token_module(name) ||
             (!structure->name.unit && !structure->name.qualified)) &&
            equal(structure->name.text, name.text))
            return structure;
    return NULL;
}

StructType *struct_for_type(Type type) {
    if (type >= FIRST_STRUCT)
        for (StructType *structure = structs; structure; structure = structure->next)
            if (structure->type == type)
                return structure;
    return NULL;
}

StructType *intern_struct(Token name) {
    if (name.generic_type)
        return intern_generic_struct(name.generic_type);
    StructType *structure = find_struct(name);
    if (!structure) {
        structure = allocate(sizeof(*structure));
        structure->name = name;
        structure->module = token_module(name);
        structure->type = structs ? structs->type + 1 : FIRST_STRUCT;
        structure->next = structs;
        structs = structure;
    }
    if (name.qualified)
        structure->external_use = name;
    return structure;
}

const char *type_name(Type type) {
    if (type >= NATIVE_C_ARRAY_BASE && type < FIRST_STRUCT)
        return "C integer array";
    if (type == NULL_CHAR4)
        return "char4?";
    if (type <= -FIRST_STRUCT && has_nullable_storage(type)) {
        StructType *structure = struct_for_type(-type);
        size_t length = strlen(structure->name.text);
        char *name = allocate(length + 2);
        memcpy(name, structure->name.text, length);
        name[length] = '?';
        name[length + 1] = 0;
        return name;
    }
    StructType *structure = struct_for_type(type);
    return structure ? structure->name.text : vo_types[type];
}

int has_nullable_storage(Type type) {
    if (type >= NULL_INTEGER && type <= NULL_TEXT)
        return 1;
    if (type == NULL_CHAR4)
        return 1;
    if (type <= -FIRST_STRUCT) {
        StructType *structure = struct_for_type(-type);
        return structure != NULL;
    }
    return 0;
}

Type base_value_type(Type type) {
    if (type >= NULL_INTEGER && type <= NULL_TEXT)
        return type - NULL_INTEGER + INTEGER;
    if (type == NULL_CHAR4)
        return CHAR4;
    return type <= -FIRST_STRUCT && has_nullable_storage(type) ? -type : type;
}

Type nullable_type(Type type) {
    if (type >= INTEGER && type <= TEXT)
        return type - INTEGER + NULL_INTEGER;
    if (type == CHAR4)
        return NULL_CHAR4;
    StructType *structure = struct_for_type(type);
    return structure && !structure->exception_type && !structure->callable_type ? -type : INVALID;
}

Type type_of(const char *text) {
    if (equal(text, "NativePtr"))
        return NATIVE_PTR;
    if (equal(text, "NativeConstPtr"))
        return NATIVE_CONST_PTR;
    for (Type type = VOID; type <= TEXT; type++)
        if (equal(text, vo_types[type]))
            return type;
    if (equal(text, "char4"))
        return CHAR4;
    return INVALID;
}

EnumMember *find_enum_member(StructType *enumeration, const char *name) {
    if (!enumeration || !enumeration->enum_type)
        return NULL;
    if (enumeration->flags_type) {
        if (equal(name, "none"))
            return enumeration->flags_none;
        if (equal(name, "all"))
            return enumeration->flags_all;
    }
    for (EnumMember *member = enumeration->enum_members; member; member = member->next)
        if (equal(member->name.text, name))
            return member;
    return NULL;
}

