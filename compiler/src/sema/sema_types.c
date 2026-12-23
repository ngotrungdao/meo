#include "sema_internal.h"
#include <string.h>


typedef struct NestedList {
    int tag, child;
    struct NestedList *next;
} NestedList;


static int intern_nested_list(int child) {
    for (NestedList *item = vo4_context->nested_lists; item; item = item->next)
        if (item->child == child)
            return item->tag;
    int tag = vo4_context->nested_lists ? vo4_context->nested_lists->tag + 1 : LIST_EMBED + 1;
    if (stored_list(tag))
        fail("too many distinct nested list types");
    NestedList *item = allocate(sizeof(*item));
    *item = (NestedList){tag, child, vo4_context->nested_lists};
    vo4_context->nested_lists = item;
    return tag;
}

int reference_list_type(Type member, int child) {
    if (!child)
        return member == WEAK ? LIST_WEAK : LIST_EMBED;
    return intern_nested_list(child) + (member == WEAK ? LIST_WEAK : 0);
}

int nested_list_child(int tag) {
    if (!nested_list(tag))
        return LIST_NONE;
    if (weak_list(tag))
        tag -= LIST_WEAK;
    for (NestedList *item = vo4_context->nested_lists; item; item = item->next)
        if (item->tag == tag)
            return item->child;
    fail("unknown nested list type");
    return LIST_NONE;
}

static int same_element(Type kind, int tag, Token left, Token right) {
    if (kind != WEAK && kind != EMBEDDED)
        return 1;
    while (nested_list(tag))
        tag = nested_list_child(tag);
    return map_or_set_tag(tag) || value_list(tag) || same_collection_referent(left, right);
}

int intern_map_type(MapType spec) {
    Type key = spec.key, value = spec.value;
    if (key == WEAK && ((value == VOID && (vo4_context->disabled_features & VO4_DISABLE_WEAK_SETS)) ||
                        (value != VOID && (vo4_context->disabled_features & VO4_DISABLE_WEAK_MAP_KEYS)))) {
        locate(spec.declaration);
        fail("%s are disabled by compiler option", value == VOID ? "weak sets" : "weak map keys");
    }
    for (MapType *type = vo4_context->map_types; type; type = type->next)
        if (type->key == key && type->value == value &&
            type->key_collection == spec.key_collection && type->value_collection == spec.value_collection &&
            same_element(key, spec.key_collection, type->key_referent_name, spec.key_referent_name) &&
            same_element(value, spec.value_collection, type->referent_name, spec.referent_name))
            return type->id;
    MapType *type = allocate(sizeof(*type));
    *type = spec;
    type->id = vo4_context->map_types ? vo4_context->map_types->id - 1 : -1;
    type->next = vo4_context->map_types;
    vo4_context->map_types = type;
    return type->id;
}

MapType *map_type(int id) {
    for (MapType *type = vo4_context->map_types; type; type = type->next)
        if (type->id == id)
            return type;
    return NULL;
}

ReferenceTraits reference_traits(int tag, RuntimeType runtime) {
    const unsigned readable = REF_ITERATE | REF_INDEX_READ;
    if (tag && runtime)
        fail("conflicting reference identities");
    if (!tag && !runtime)
        return (ReferenceTraits){0};
    if (map_or_set_tag(tag)) {
        const MapType *map = map_type(tag);
        if (!map)
            fail("unknown map type");
        if (map->value == VOID)
            return (ReferenceTraits){REF_SET, "Set", REF_ITERATE, map};
        unsigned access = map->value == EMBEDDED ? readable : readable | REF_INDEX_WRITE;
        return (ReferenceTraits){REF_MAP, "Map", access, map};
    }
    if (list_tag(tag)) {
        unsigned access = stored_list(tag) ? readable | REF_INDEX_WRITE : readable;
        return (ReferenceTraits){REF_LIST, "List", access, NULL};
    }

    return runtime_traits(runtime);
}

/* Decode the interned representation once for all semantic walkers.
   List chains carry a leaf class, while maps store each referent separately. */
CollectionShape collection_shape(int tag, Class *leaf) {
    ReferenceTraits traits = reference_traits(tag, RT_NONE);
    if (traits.map) {
        const MapType *map = traits.map;
        return (CollectionShape){traits.name, traits.kind == REF_SET ? 1u : 2u,
            {{map->key, map->key_collection, map->key_referent},
             {map->value, map->value_collection, map->referent}}};
    }
    if (traits.kind != REF_LIST)
        return (CollectionShape){0};
    if (value_list(tag))
        return (CollectionShape){traits.name, 1, {{list_element_type(tag), 0, NULL}}};
    return (CollectionShape){traits.name, 1, {{weak_list(tag) ? WEAK : EMBEDDED,
                                              nested_list_child(tag), leaf}}};
}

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
int generic_value_candidate(Type type) {
    Type base = base_value_type(type);
    return is_primitive_scalar(base) || base == TEXT || struct_for_type(base) != NULL;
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
    "c_callback_int64", "c_callback_done",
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
_Static_assert(sizeof(vo_types) / sizeof(*vo_types) == NATIVE_C_ARRAY_BASE,
               "vo_types must match the built-in type IDs");

StructType *find_struct(Token name) {
    if (name.generic_type)
        return generic_struct_export(name) < 0 ? NULL : intern_generic_struct(name.generic_type);
    for (StructType *structure = vo4_context->structs; structure; structure = structure->next)
        if ((structure->module == token_module(name) ||
             (!structure->name.unit && !structure->name.qualified)) &&
            equal(structure->name.text, name.text))
            return structure;
    return NULL;
}

StructType *struct_for_type(Type type) {
    if (type >= FIRST_STRUCT)
        for (StructType *structure = vo4_context->structs; structure; structure = structure->next)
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
        structure->type = vo4_context->structs ? vo4_context->structs->type + 1 : FIRST_STRUCT;
        structure->next = vo4_context->structs;
        vo4_context->structs = structure;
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

