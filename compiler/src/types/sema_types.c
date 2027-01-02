#include "../sema/sema_internal.h"
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>

void require_nonopaque_field(StructType *type) {
    if (type && type->native_opaque)
        fail("opaque C struct '%s' cannot be stored in a field", type->name.text);
}

/* Resolved value positions only. Preserve the presence diagnostic before
   comparing base types. Callers decide when a speculative type is ready. */
ValueRelation value_relation(Type expected, Type actual, int optional) {
    if (optional && !has_nullable_storage(expected)) return VALUE_NEEDS_PRESENCE;
    return actual == base_value_type(expected) ? VALUE_MATCH : VALUE_WRONG_TYPE;
}

/* Tokens contain the unsigned magnitude. Do not negate INT64_MIN. */
int integer_literal_fits(const char *text, Type type, int negative, uint64_t *magnitude) {
    uint64_t limit = integer_maximum(type);
    if (negative) limit = type >= TYPE_UINT8 ? 0 : limit + 1;
    errno = 0;
    *magnitude = strtoull(text, NULL, 10);
    return errno != ERANGE && *magnitude <= limit;
}

int float_literal_fits(const char *text, Type type, double *number) {
    errno = 0;
    *number = type == FLOAT32 ? (double)strtof(text, NULL) : strtod(text, NULL);
    /* Some CRTs report ERANGE for representable subnormals or a tiny
       magnitude rounded up to the minimum normal. */
    double limit = type == FLOAT32 ? FLT_MIN : DBL_MIN;
    return isfinite(*number) && (errno != ERANGE || (*number != 0 && fabs(*number) <= limit));
}


typedef struct NestedList {
    int tag, child;
    struct NestedList *next;
} NestedList;


/* Keep the sign in the low bit so nullable struct IDs remain distinct.
   Check the widened result before narrowing to the V1 positive tag. */
int value_list_type(Type type) {
    int64_t magnitude = type < 0 ? -(int64_t)type : type;
    int64_t tag = LIST_VALUE_BASE + 2 * magnitude + (type < 0);
    if (tag > INT_MAX) fatal_error("internal error: list element type exceeds tag range");
    return (int)tag;
}

static int intern_nested_list(int child) {
    for (NestedList *item = meo_context->nested_lists; item; item = item->next)
        if (item->child == child)
            return item->tag;
    int tag = meo_context->nested_lists ? meo_context->nested_lists->tag + 1 : LIST_EMBED + 1;
    if (stored_list(tag))
        fail("too many distinct nested list types");
    NestedList *item = allocate(sizeof(*item));
    *item = (NestedList){tag, child, meo_context->nested_lists};
    meo_context->nested_lists = item;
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
    for (NestedList *item = meo_context->nested_lists; item; item = item->next)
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

int weak_collection_disabled(int set) {
    unsigned feature = set ? MEO_DISABLE_WEAK_SETS : MEO_DISABLE_WEAK_MAP_KEYS;
    return (meo_context->disabled_features & feature) != 0;
}

void require_weak_collection_feature(Token use, int weak_key, int set) {
    if (weak_key && weak_collection_disabled(set)) {
        locate(use);
        fail("%s are disabled by compiler option", set ? "weak sets" : "weak map keys");
    }
}

int intern_map_type(MapType spec) {
    Type key = spec.key, value = spec.value;
    require_weak_collection_feature(spec.declaration, key == WEAK, value == VOID);
    for (MapType *type = meo_context->map_types; type; type = type->next)
        if (type->key == key && type->value == value && type->stream_value == spec.stream_value &&
            type->key_collection == spec.key_collection && type->value_collection == spec.value_collection &&
            same_element(key, spec.key_collection, type->key_referent_name, spec.key_referent_name) &&
            same_element(value, spec.value_collection, type->referent_name, spec.referent_name))
            return type->id;
    MapType *type = allocate(sizeof(*type));
    *type = spec;
    type->id = meo_context->map_types ? meo_context->map_types->id - 1 : -1;
    type->next = meo_context->map_types;
    meo_context->map_types = type;
    return type->id;
}

MapType *map_type(int id) {
    for (MapType *type = meo_context->map_types; type; type = type->next)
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
        unsigned access = map->stream_value ? 0 : map->value == EMBEDDED ? readable : readable | REF_INDEX_WRITE;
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

/* Diagnostics and debug metadata describe the same invariant storage. */
const char *reference_type_name(Class *leaf, int tag) {
    if (!tag) return leaf ? leaf->name.text : "object";
    CollectionShape shape = collection_shape(tag, leaf);
    if (!shape.count) return "reference";
    if (map_or_set_tag(tag) && map_type(tag)->stream_value)
        return "Map<int64, embed net.TcpStream>";
    const char *roles[2], *names[2];
    size_t length = strlen(shape.name) + 3;
    for (unsigned i = 0; i < shape.count; ++i) {
        CollectionMember part = shape.members[i];
        roles[i] = part.type == WEAK ? "weak " : part.type == EMBEDDED ? "embed " : "";
        names[i] = *roles[i] ? reference_type_name(part.referent, part.child) : type_name(part.type);
        length += strlen(roles[i]) + strlen(names[i]) + (i ? 2 : 0);
    }
    char *name = allocate(length);
    snprintf(name, length, "%s<%s%s%s%s%s>", shape.name, roles[0], names[0],
             shape.count == 2 ? ", " : "", shape.count == 2 ? roles[1] : "",
             shape.count == 2 ? names[1] : "");
    return name;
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
static const char *const meo_types[] = {
    "invalid", "void", "int64", "int8", "int16", "int32", "uint8", "uint16", "uint32", "uint64",
    "float64", "float32", "bool", "string",
    "int64?", "int8?", "int16?", "int32?", "uint8?", "uint16?", "uint32?", "uint64?",
    "float64?", "float32?", "bool?", "string?", "char4", "char4?", "object", "weak reference",
    "embedded object", "NativePtr", "cstring", "nativebuffer", "const nativebuffer",
    "c_callback_int64", "c_callback_done",
    "c_int", "c_size_t", "c_long", "c_unsigned_long", "c_ptrdiff_t", "c_intptr_t", "c_uintptr_t",
    "c_char", "c_signed_char", "c_unsigned_char", "c_short", "c_unsigned_short", "c_unsigned_int",
    "c_long_long", "c_unsigned_long_long", "c_intmax_t", "c_uintmax_t",
    "nativeresource", "NativeConstPtr", "c_reply", "c_inout uint8[]", "c_in uint8[]",
    "c_inout int32[]", "c_in int32[]",
    "c_inout int64[]", "c_in int64[]", "c_inout int8[]", "c_in int8[]",
    "c_inout int16[]", "c_in int16[]", "c_inout uint16[]", "c_in uint16[]",
    "c_inout uint32[]", "c_in uint32[]", "c_inout uint64[]", "c_in uint64[]",
    "c_inout float64[]", "c_in float64[]", "c_inout float32[]", "c_in float32[]",
    "c_inout char4[]", "c_in char4[]", "c_inout bool[]", "c_in bool[]"
};
_Static_assert(sizeof(meo_types) / sizeof(*meo_types) == NATIVE_C_ARRAY_BASE,
               "meo_types must match the built-in type IDs");

StructType *find_struct(Token name) {
    StructType *found = NULL;
    if (name.generic_type)
        found = generic_alias_export(name) < 0 ? NULL :
            intern_generic_alias(name.generic_type);
    else {
        DeclarationName key = declaration_name(name);
        for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
            /* Compiler-provided structures without a source are visible everywhere. */
            Module *owner = structure->name.unit || structure->name.qualified ? structure->module : key.module;
            if (same_name_key((DeclarationName){owner, structure->name.text}, key)) {
                found = structure;
                break;
            }
        }
    }
    if (found)
        semantic_observe(MEO_SEMANTIC_STRUCT_REFERENCE, &name, INVALID,
                         found, NULL);
    return found;
}

StructType *struct_for_type(Type type) {
    if (type >= FIRST_STRUCT)
        for (StructType *structure = meo_context->structs; structure; structure = structure->next)
            if (structure->type == type)
                return structure;
    return NULL;
}

StructType *intern_struct(Token name) {
    if (name.generic_type)
        return intern_generic_alias(name.generic_type);
    StructType *structure = find_struct(name);
    if (!structure) {
        structure = allocate(sizeof(*structure));
        structure->name = name;
        structure->module = token_module(name);
        structure->type = meo_context->structs ? meo_context->structs->type + 1 : FIRST_STRUCT;
        structure->next = meo_context->structs;
        meo_context->structs = structure;
    }
    if (name.qualified)
        structure->external_use = name;
    if (structure)
        semantic_observe(MEO_SEMANTIC_STRUCT_REFERENCE, &name, INVALID,
                         structure, NULL);
    return structure;
}

const char *type_name(Type type) {
    if (type >= NATIVE_C_ARRAY_BASE && type < FIRST_STRUCT)
        return "C integer array";
    if (type == NULL_CHAR4)
        return "char4?";
    StructType *optional = nullable_structure(type);
    if (optional) {
        size_t length = strlen(optional->name.text);
        char *name = allocate(length + 2);
        memcpy(name, optional->name.text, length);
        name[length] = '?';
        name[length + 1] = 0;
        return name;
    }
    StructType *structure = struct_for_type(type);
    return structure ? structure->name.text : meo_types[type];
}

StructType *nullable_structure(Type type) {
    return nullable_struct_tag(type) && type != INT_MIN ? struct_for_type(-type) : NULL;
}

int has_nullable_storage(Type type) {
    return nullable_scalar(type) || type == NULL_TEXT || nullable_structure(type) != NULL;
}

Type base_value_type(Type type) {
    if (type >= NULL_INTEGER && type <= NULL_TEXT)
        return type - NULL_INTEGER + INTEGER;
    if (type == NULL_CHAR4)
        return CHAR4;
    StructType *structure = nullable_structure(type);
    return structure ? structure->type : type;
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
        if (equal(text, meo_types[type]))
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

uint64_t checked_integer_literal(const char *text, Type type, int negative) {
    uint64_t magnitude;
    if (!integer_literal_fits(text, type, negative, &magnitude))
        fail("%s literal is out of range", type_name(type));
    return magnitude;
}

double checked_float_literal(const char *text, Type type) {
    double number;
    if (!float_literal_fits(text, type, &number))
        fail("%s literal is out of range", type_name(type));
    return number;
}
