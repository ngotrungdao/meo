#include "compiler_internal.h"
#include "compiler.h"
#include <string.h>

Binding *locals;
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
    if (type == INTEGER || type == BOOL || type == TEXT)
        return 1;
    StructType *structure = struct_for_type(type);
    if (!structure || structure->callable_type || structure->exception_type)
        return 0;
    for (Binding *field = structure->fields; field; field = field->next)
        if (!map_key_supported(field->type))
            return 0;
    return 1;
}
Class *current_class;
StructType *current_struct;
StructType *struct_layouts;
static Binding *declared;
static const char *const vo_types[] = {
    "invalid", "void", "int64", "float64", "float32", "bool", "string",
    "int64?", "float64?", "float32?", "bool?", "string?", "object", "weak reference",
    "embedded object", "NativePtr", "cstring", "nativebuffer", "const nativebuffer",
    "c_int", "c_size_t", "nativeresource"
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

void validate_selective_imports(SourceUnit *units) {
    for (SourceUnit *unit = units; unit; unit = unit->next) {
        for (ModuleImport *entry = unit->imports; entry; entry = entry->next) {
            for (ImportSelection *selection = entry->selections; selection; selection = selection->next) {
                Token name = selection->name;
                StructType *local_struct = find_struct(name);
                if (find_function(name) || generic_function_export(name) >= 0 ||
                    generic_class_export(name) >= 0 || generic_struct_export(name) >= 0 ||
                    find_class(name) || (local_struct && local_struct->defined)) {
                    locate(name);
                    fail("imported name '%s' conflicts with a declaration in module '%s'", name.text, unit->module->name);
                }

                name.qualified = entry->module;
                Class *class_type = find_class(name);
                StructType *structure = find_struct(name);
                int builtin_child = is_builtin_process_module(entry->module) && equal(name.text, "ChildProcess");
                int builtin_decoder = is_builtin_native_module(entry->module) && equal(name.text, "Utf8Decoder");
                int found = builtin_child || builtin_decoder || class_type || (structure && structure->defined);
                int exported = (class_type && class_type->exported) ||
                               (structure && structure->defined && structure->exported) || builtin_child || builtin_decoder;
                for (Function *function = functions; function; function = function->next) {
                    if (token_module(function->name) == entry->module && equal(function->name.text, name.text)) {
                        found = 1;
                        exported |= function->exported;
                    }
                }
                int generic_struct = generic_struct_export(name);
                found |= generic_struct >= 0;
                exported |= generic_struct == 1;
                int generic_class = generic_class_export(name);
                found |= generic_class >= 0;
                exported |= generic_class == 1;
                int generic = generic_function_export(name);
                found |= generic >= 0;
                exported |= generic == 1;
                if (!found) {
                    locate(name);
                    fail("module '%s' has no declaration '%s'", entry->module->name, name.text);
                }
                require_visible(name, exported);
            }
        }
    }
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

static Function *find_struct_method(StructType *structure, const char *name) {
    for (Function *method = structure->methods; method; method = method->next)
        if (equal(method->name.text, name))
            return method;
    return NULL;
}

Function *resolve_struct_method(Expression *e, StructType *structure) {
    if (e->weak_access)
        fail("struct methods use '.' on a non-null value");
    Function *method = find_struct_method(structure, e->token.text);
    if (method && method->static_method)
        method = NULL;
    if (!method)
        fail("struct '%s' has no method '%s'", structure->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (method->name.text[0] == '_' && current_struct != structure)
        fail("method '%s' is private", method->name.text);
    return method;
}

Function *resolve_enum_static_method(Expression *e, StructType *enumeration) {
    if (!enumeration || !enumeration->enum_type)
        return NULL;
    for (Function *method = enumeration->methods; method; method = method->next) {
        if (method->static_method && equal(method->name.text, e->token.text)) {
            if (method->name.text[0] == '_' && current_struct != enumeration)
                fail("method '%s' is private", method->name.text);
            return method;
        }
    }
    return NULL;
}

const char *type_name(Type type) {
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
    if (type <= -FIRST_STRUCT) {
        StructType *structure = struct_for_type(-type);
        return structure != NULL;
    }
    return 0;
}

Type base_value_type(Type type) {
    if (type >= NULL_INTEGER && type <= NULL_TEXT)
        return type - NULL_INTEGER + INTEGER;
    return type <= -FIRST_STRUCT && has_nullable_storage(type) ? -type : type;
}

Type nullable_type(Type type) {
    if (type >= INTEGER && type <= TEXT)
        return type - INTEGER + NULL_INTEGER;
    StructType *structure = struct_for_type(type);
    return structure && !structure->exception_type && !structure->callable_type ? -type : INVALID;
}

Type type_of(const char *text) {
    if (equal(text, "NativePtr"))
        return NATIVE_PTR;
    for (Type type = VOID; type <= TEXT; type++)
        if (equal(text, vo_types[type]))
            return type;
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

Binding *find_local(const char *name) {
    for (Binding *local = locals; local; local = local->next)
        if (equal(local->name, name))
            return local;
    return NULL;
}

void bind(const char *name, Type type) {
    Binding *local;
    if (type == VOID)
        fail("variable '%s' cannot have type void", name);
    for (Binding *previous = declared; previous; previous = previous->next_declared)
        if (equal(previous->name, name))
            fail("duplicate variable '%s'", name);
    local = allocate(sizeof(*local));
    *local = (Binding){name, type, locals, declared};
    locals = local;
    declared = local;
}

void reset_bindings(void) {
    locals = NULL;
    declared = NULL;
}

int comparison(const char *operator) {
    return strchr("=!<>", *operator) != NULL;
}

Function *find_function(Token name) {
    for (Function *function = functions; function; function = function->next)
        if (!function->specialization_id && token_module(function->name) == token_module(name) &&
            equal(function->name.text, name.text))
            return function;
    return NULL;
}

unsigned parameter_count(Function *function) {
    unsigned count = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        ++count;
    return count;
}

static Function *find_function_with_arity(Token name, unsigned count) {
    for (Function *function = functions; function; function = function->next)
        if (!function->specialization_id && token_module(function->name) == token_module(name) &&
            equal(function->name.text, name.text) && parameter_count(function) == count)
            return function;
    return NULL;
}

Function *find_function_call(Expression *call) {
    if (call->specialization)
        return call->specialization;
    unsigned count = 0;
    for (Expression *argument = call->arguments; argument; argument = argument->next)
        ++count;
    Function *function = find_function_with_arity(call->token, count);
    if (function)
        require_visible(call->token, function->exported);
    return function;
}

static Function *find_own_method(Class *owner, const char *name) {
    for (Function *method = owner->methods; method; method = method->next)
        if (equal(method->name.text, name))
            return method;
    return NULL;
}

Function *find_method(Class *owner, const char *name) {
    for (; owner; owner = owner->base) {
        Function *method = find_own_method(owner, name);
        if (method)
            return method;
    }
    return NULL;
}

static Binding *find_field(Class *owner, const char *name) {
    for (; owner; owner = owner->base)
        for (Binding *field = owner->fields; field; field = field->next)
            if (equal(field->name, name))
                return field;
    return NULL;
}

static Binding *find_static_field(Class *owner, const char *name) {
    for (; owner; owner = owner->base)
        for (Binding *field = owner->static_fields; field; field = field->next)
            if (equal(field->name, name))
                return field;
    return NULL;
}

static void check_member_access(Class *owner, const char *name, const char *kind, int protected_member) {
    if (name[0] == '_' && current_class != owner)
        fail("%s '%s' is private", kind, name);
    if (protected_member && !is_subclass(current_class, owner))
        fail("%s '%s' is protected", kind, name);
}

Function *resolve_method(Expression *e, Binding *receiver) {
    Function *method;
    if (receiver->type == OBJECT && equal(receiver->name, "this"))
        fail("constructor 'this' cannot call instance methods");
    if ((receiver->type != OBJECT) != e->weak_access)
        fail("use '%s' for this method call", receiver->type == OBJECT ? "." : "?.");
    method = find_method(receiver->class_type, e->token.text);
    if (!method)
        fail("class '%s' has no method '%s'", receiver->class_type->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (method->static_method)
        fail("static method '%s' must be called on its class", method->name.text);
    check_member_access(method->owner, method->name.text, "method", method->protected_member);
    return method;
}

Function *resolve_static_method(Expression *e, Class *owner) {
    require_visible(e->left->token, owner->exported);
    Function *method = find_method(owner, e->token.text);
    if (!method)
        fail("class '%s' has no static method '%s'", owner->name.text, e->token.text);
    if (e->type_arguments && !method->generic_template)
        fail("method '%s' is not generic", e->token.text);
    if (!method->static_method)
        fail("instance method '%s' requires an object receiver", method->name.text);
    check_member_access(method->owner, method->name.text, "method", method->protected_member);
    return method;
}

Class *find_class(Token name) {
    if (name.generic_type)
        return generic_struct_export(name) >= 0 ? NULL : resolve_generic_class(name.generic_type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        if (token_module(class_type->name) == token_module(name) && equal(class_type->name.text, name.text))
            return class_type;
    return NULL;
}

Class *require_class(Token name) {
    Class *class_type = find_class(name);
    if (!class_type) {
        locate(name);
        if (find_struct(name))
            fail("struct '%s' is a value and cannot be used as an object reference", name.text);
        if (generic_interface_export(name) >= 0)
            fail("generic interface '%s' requires explicit type arguments", name.text);
        if (generic_class_export(name) >= 0)
            fail("generic class '%s' requires explicit type arguments", name.text);
        fail("unknown class '%s'", name.text);
    }
    require_visible(name, class_type->exported);
    return class_type;
}

int is_subclass(Class *actual, Class *expected) {
    for (; actual; actual = actual->base)
        if (actual == expected)
            return 1;
    return 0;
}

int implements_interface(Class *actual, Class *interface_type) {
    for (; actual; actual = actual->base)
        for (InterfaceLink *link = actual->interfaces; link; link = link->next)
            if (link->type == interface_type)
                return 1;
    return 0;
}

void require_concrete(Class *class_type) {
    if (class_type->interface_type)
        fail("cannot construct interface '%s'", class_type->name.text);
    if (class_type->abstract_class)
        fail("cannot construct abstract class '%s'", class_type->name.text);
}

static Binding *lookup_binding(Expression *e);

static Class *weak_result_class(Function *function) {
    if (function->type != WEAK)
        return NULL;
    if (!function->result_class)
        function->result_class = require_class(function->result_class_name);
    return function->result_class;
}

static Function *lookup_result_method(Expression *e) {
    Function *method = NULL;
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *owner = find_class(e->left->token);
        if (owner)
            method = resolve_static_method(e, owner);
        else {
            StructType *enumeration = find_struct(e->left->token);
            if (enumeration && enumeration->enum_type)
                method = resolve_enum_static_method(e, enumeration);
        }
    }
    if (!method) {
        Type type = hint(e->left);
        StructType *structure = struct_for_type(type);
        if (structure)
            method = resolve_struct_method(e, structure);
        else {
            Binding *owner = lookup_binding(e->left);
            if (owner && owner->class_type && !owner->list_type)
                method = resolve_method(e, owner);
        }
    }
    return method;
}

static Binding *lookup_binding(Expression *e) {
    Binding *binding = NULL;
    if (e->kind == VARIABLE) {
        binding = find_local(e->token.text);
        if (binding && binding->smart_class) {
            Binding *narrowed = allocate(sizeof(*narrowed));
            *narrowed = *binding;
            narrowed->class_type = binding->smart_class;
            binding = narrowed;
        }
    } else if (e->kind == CALL) {
        Binding *local = e->left && e->left->kind == VARIABLE ?
                         find_local(e->left->token.text) : NULL;
        StructType *callable = struct_for_type(local ? local->type :
                                               e->left ? hint(e->left) : INVALID);
        Class *result = NULL;
        if (callable && callable->callable_type && callable->callable_result == WEAK) {
            result = callable->callable_result_class;
        } else if (!callable || !callable->callable_type) {
            Function *function = find_function_call(e);
            if (!function)
                function = infer_generic_call(e, INVALID, 1);
            if (function && function->type == WEAK)
                result = weak_result_class(function);
        }
        if (result) {
            binding = allocate(sizeof(*binding));
            binding->type = WEAK;
            binding->class_type = result;
        }
    } else if (e->kind == METHOD) {
        Function *method = lookup_result_method(e);
        if (method && method->generic_template)
            method = infer_generic_method(e, method, INVALID, 1);
        if (method && method->type == WEAK) {
            binding = allocate(sizeof(*binding));
            binding->type = WEAK;
            binding->class_type = weak_result_class(method);
        }
    } else if (e->kind == CAST) {
        binding = allocate(sizeof(*binding));
        binding->type = WEAK;
        binding->class_type = require_class(e->token);
    }
    else if (e->kind == FIELD)
        binding = resolve_field(e);
    else if (e->kind == INDEX) {
        Binding *list = resolve_list_receiver(e);
        if (list->list_type < 0) {
            MapType *map = map_type(list->list_type);
            if (map->value != WEAK && map->value != EMBEDDED)
                return NULL;
            binding = allocate(sizeof(*binding));
            binding->type = map->value;
            binding->class_type = map->referent;
            return binding;
        }
        if (list->list_type >= LIST_VALUE_BASE || list->list_type == LIST_UTF8_DECODER || list->list_type == LIST_CHILD_PROCESS || list->list_type == LIST_NATIVE_BUFFER ||
            list->list_type == LIST_NATIVE_RESOURCE)
            return NULL;
        binding = allocate(sizeof(*binding));
        binding->type = list->list_type == LIST_WEAK ? WEAK : EMBEDDED;
        binding->class_type = list->class_type;
    }
    return binding;
}

Binding *object_binding(Expression *e) {
    Binding *binding = lookup_binding(e);
    if (!binding || (!binding->class_type && !binding->list_type))
        fail("expected a managed object reference");
    return binding;
}

Binding *object_binding_expected(Expression *e, Class *expected) {
    if (expected && !e->specialization) {
        if (e->kind == CALL && (!e->left || e->left->kind != VARIABLE ||
                                !find_local(e->left->token.text)) &&
            generic_signature(e->token))
            infer_generic_weak_call(e, expected, 1);
        else if (e->kind == METHOD) {
            Function *method = lookup_result_method(e);
            if (method && method->generic_template)
                infer_generic_weak_method(e, method, expected, 1);
        }
    }
    return object_binding(e);
}

Function *resolve_bound_method(Expression *e, Binding **receiver) {
    if (!e || e->kind != FIELD)
        return NULL;
    Binding *owner = lookup_binding(e->left);
    if (!owner || !owner->class_type || owner->list_type ||
        find_field(owner->class_type, e->token.text) ||
        find_static_field(owner->class_type, e->token.text) ||
        !find_method(owner->class_type, e->token.text))
        return NULL;
    *receiver = owner;
    return resolve_method(e, owner);
}

Class *reference_class(Token name, int list_type) {
    if (list_type < 0 || list_type >= LIST_VALUE_BASE || list_type == LIST_UTF8_DECODER || list_type == LIST_CHILD_PROCESS || list_type == LIST_NATIVE_BUFFER ||
        list_type == LIST_NATIVE_RESOURCE)
        return NULL;
    Class *type = require_class(name);
    if (list_type == LIST_EMBED && type->interface_type)
        fail("an embedded list requires a class element type");
    return type;
}

Binding *resolve_list_receiver(Expression *e) {
    Binding *receiver = object_binding(e->left);
    if (!receiver->list_type)
        fail("list operation requires List<embed T>");
    if (receiver->list_type == LIST_NATIVE_RESOURCE && e->kind == INDEX)
        fail("NativeResource does not support indexing");
    if (receiver->list_type == LIST_CHILD_PROCESS && e->kind == INDEX)
        fail("ChildProcess does not support indexing");
    if (receiver->list_type == LIST_UTF8_DECODER && e->kind == INDEX)
        fail("Utf8Decoder does not support indexing");
    if (receiver->list_type < 0 && map_type(receiver->list_type)->value == VOID && e->kind == INDEX)
        fail("set elements are accessed with contains() or for-in");
    if ((receiver->type != OBJECT) != e->weak_access) {
        if (e->kind == INDEX)
            fail("use %s for this list index", receiver->type == OBJECT ? "'[index]'" : "'?.[index]'");
        fail("use '%s' for this list method", receiver->type == OBJECT ? "." : "?.");
    }
    return receiver;
}

Binding *resolve_field(Expression *e) {
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        Class *class_type = find_class(e->left->token);
        if (class_type) {
            require_visible(e->left->token, class_type->exported);
            Binding *field = find_static_field(class_type, e->token.text);
            if (!field)
                fail("class '%s' has no static property '%s'", class_type->name.text, e->token.text);
            if (e->weak_access)
                fail("static properties use '.'");
            check_member_access(field->declaring_class, field->name, "property", field->protected_member);
            return field;
        }
    }
    Binding *owner = lookup_binding(e->left);
    StructType *structure = struct_for_type(base_value_type(owner ? owner->type : hint(e->left)));
    if (structure) {
        if (e->weak_access)
            fail("struct fields use '.'");
        for (Binding *field = structure->fields; field; field = field->next) {
            if (equal(field->name, e->token.text)) {
                if (field->name[0] == '_' && current_struct != structure)
                    fail("field '%s' is private", field->name);
                return field;
            }
        }
        fail("struct '%s' has no field '%s'", structure->name.text, e->token.text);
    }
    if (!owner || !owner->class_type)
        fail("expected a managed object or struct value");
    if (owner->list_type)
        fail("a list has no field '%s'", e->token.text);
    if ((owner->type != OBJECT) != e->weak_access)
        fail("use '%s' for %s field access", owner->type == OBJECT ? "." : "?.",
             owner->type == WEAK ? "weak" : owner->type == EMBEDDED ? "embedded" : "strong");
    Binding *field = find_field(owner->class_type, e->token.text);
    if (!field && find_static_field(owner->class_type, e->token.text))
        fail("static property '%s' must be accessed on its class", e->token.text);
    if (!field)
        fail("class '%s' has no field '%s'", owner->class_type->name.text, e->token.text);
    check_member_access(field->declaring_class, field->name, "field", field->protected_member);
    return field;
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
        {"tryParseFloat32", "vo_string_try_parse_float32", NULL_FLOAT32, {0}},
        {"parseFloat32", "vo_string_try_parse_float32", FLOAT32, {0}},
        {"tryParseFloat64", "vo_string_try_parse_float64", NULL_FLOAT, {0}},
        {"parseFloat64", "vo_string_try_parse_float64", FLOAT, {0}},
        {"tryParseBool", "vo_string_try_parse_bool", NULL_BOOL, {0}},
        {"parseBool", "vo_string_try_parse_bool", BOOL, {0}},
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
    case LITERAL:
        return e->token.kind == STRING || e->token.kind == TEMPLATE ? TEXT : INVALID;
    case NEW_OBJECT:
        return INVALID;
    case CAST:
        return WEAK;
    case TYPE_TEST:
        return BOOL;
    case INDEX: {
        int list_type = resolve_list_receiver(e)->list_type;
        if (list_type == LIST_NATIVE_BUFFER)
            return INTEGER;
        if (list_type < 0)
            return base_value_type(map_type(list_type)->value);
        return list_type >= LIST_VALUE_BASE ? base_value_type(list_element_type(list_type)) :
               list_type == LIST_WEAK ? WEAK : EMBEDDED;
    }
    case METHOD: {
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
        if (receiver_type == TEXT)
            return base_value_type(string_operation(e->token)->result);
        if (receiver_type == INTEGER || receiver_type == FLOAT || receiver_type == FLOAT32 ||
            receiver_type == BOOL || receiver_type == INVALID) {
            if (equal(e->token.text, "toString"))
                return TEXT;
            if (equal(e->token.text, "toFloat64"))
                return FLOAT;
            if (equal(e->token.text, "toFloat32") || equal(e->token.text, "tryToFloat32"))
                return FLOAT32;
            if (equal(e->token.text, "toInt64") || equal(e->token.text, "tryToInt64"))
                return INTEGER;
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
        if (receiver->list_type == LIST_NATIVE_BUFFER)
            return equal(e->token.text, "count") ? INTEGER :
                   equal(e->token.text, "resize") ? VOID :
                   equal(e->token.text, "writeUtf8") ? INTEGER : INVALID;
        if (receiver->list_type == LIST_UTF8_DECODER)
            return equal(e->token.text, "decode") ? TEXT : VOID;
        if (receiver->list_type == LIST_NATIVE_RESOURCE)
            return equal(e->token.text, "isOpen") ? BOOL :
                   equal(e->token.text, "copyUtf8Z") ? TEXT : VOID;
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
        if (receiver->list_type == LIST_WEAK && equal(e->token.text, "removeExpired"))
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

static void validate_parameters(Function *function) {
    if (function->generic_template)
        return;
    if (function->type == WEAK)
        weak_result_class(function);
    StructType *result = struct_for_type(base_value_type(function->type));
    if (result && result->exception_type) {
        locate(function->name);
        fail("functions cannot return exception values");
    }
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        if (parameter->type == VOID)
            fail("parameter '%s' cannot have type void", parameter->name);
        StructType *parameter_type = struct_for_type(base_value_type(parameter->type));
        if (parameter_type && parameter_type->exception_type) {
            locate(function->name);
            fail("functions cannot accept exception values");
        }
        if (parameter->type == WEAK && !parameter->class_type) {
            parameter->class_type = reference_class(parameter->class_name, parameter->list_type);
        }
    }
}

static void order_classes(void) {
    Class *remaining = classes;
    Class **tail = &classes;
    while (remaining) {
        int progress = 0;
        for (Class **link = &remaining; *link;) {
            Class *class_type = *link;
            if (class_type->base && !class_type->base->ordered) {
                link = &class_type->next;
                continue;
            }
            *link = class_type->next;
            class_type->next = NULL;
            class_type->ordered = 1;
            *tail = class_type;
            tail = &class_type->next;
            progress = 1;
        }
        if (!progress) {
            locate(remaining->name);
            fail("inheritance cycle involving '%s'", remaining->name.text);
        }
    }
}

int same_function_signature(Function *method, Function *inherited) {
    Binding *left = method->parameters, *right = inherited->parameters;
    if (method->type != inherited->type ||
        (method->type == WEAK && method->result_class != inherited->result_class))
        return 0;
    for (; left && right; left = left->next, right = right->next)
        if (left->type != right->type || left->class_type != right->class_type ||
            left->list_type != right->list_type ||
            left->named_parameter != right->named_parameter ||
            (left->named_parameter && !equal(left->name, right->name)))
            return 0;
    return !left && !right;
}

static void validate_inheritance(Class *class_type) {
    Class *base = class_type->base;
    locate(class_type->name);
    for (Binding *field = class_type->fields; field; field = field->next) {
        if (field->protected_member && field->name[0] == '_')
            fail("protected field '%s' cannot use the private prefix", field->name);
        if (find_field(base, field->name) || find_method(base, field->name))
            fail("field '%s' conflicts with an inherited member", field->name);
    }
    for (Binding *field = class_type->static_fields; field; field = field->next) {
        if (find_field(base, field->name) || find_static_field(base, field->name) ||
            find_method(base, field->name))
            fail("static property '%s' conflicts with an inherited member", field->name);
    }
    for (Function *method = class_type->methods; method; method = method->next) {
        Function *inherited = find_method(base, method->name.text);
        locate(method->name);
        if (method->protected_member && method->name.text[0] == '_')
            fail("protected method '%s' cannot use the private prefix", method->name.text);
        if ((method->declares_virtual || method->abstract_method) && method->name.text[0] == '_')
            fail("virtual method '%s' cannot be private", method->name.text);
        if (method->abstract_method && !class_type->abstract_class && !class_type->interface_type)
            fail("abstract method '%s' requires an abstract class", method->name.text);
        if (find_field(base, method->name.text))
            fail("method '%s' conflicts with an inherited member", method->name.text);
        if (find_static_field(base, method->name.text))
            fail("method '%s' conflicts with an inherited static property", method->name.text);
        if (method->declares_override) {
            if (!inherited || !inherited->virtual_root)
                fail("method '%s' has no virtual base method to override", method->name.text);
            if (!same_function_signature(method, inherited))
                fail("override '%s' must match the base signature", method->name.text);
            if (method->protected_member != inherited->protected_member)
                fail("override '%s' must preserve base visibility", method->name.text);
            method->virtual_root = inherited->virtual_root;
        } else {
            if (inherited)
                fail("method '%s' conflicts with an inherited member; virtual overrides require override",
                     method->name.text);
            if (method->declares_virtual || method->abstract_method)
                method->virtual_root = method;
        }
    }
    if (base && !class_type->constructor && base->constructor) {
        locate(class_type->name);
        if (base->constructor->parameters)
            fail("class '%s' requires a constructor that calls super(...)",
                 class_type->name.text);
        Function *constructor = allocate(sizeof(*constructor));
        constructor->name = (Token){NAME, "constructor", class_type->name.line, class_type->name.path,
                                    class_type->name.unit};
        constructor->type = VOID;
        constructor->owner = class_type;
        class_type->constructor = constructor;
    }
}

static void validate_contracts(Class *class_type) {
    if (class_type->interface_type)
        return;
    locate(class_type->name);
    for (Class *ancestor = class_type; ancestor; ancestor = ancestor->base) {
        if (!class_type->abstract_class) {
            for (Function *method = ancestor->methods; method; method = method->next)
                if (method->abstract_method && find_method(class_type, method->name.text)->abstract_method)
                    fail("class '%s' must implement abstract method '%s'", class_type->name.text,
                         method->name.text);
        }
        for (InterfaceLink *link = ancestor->interfaces; link; link = link->next) {
            for (Function *required = link->type->methods; required; required = required->next) {
                Function *implementation = find_method(class_type, required->name.text);
                if (implementation) {
                    if (implementation->static_method || implementation->protected_member ||
                        implementation->generic_template != required->generic_template ||
                        (required->generic_template ?
                         !generic_method_signature_matches(implementation, required) :
                         !same_function_signature(implementation, required)))
                        fail("method '%s' must be public and match interface '%s'", required->name.text,
                             link->type->name.text);
                    if (required->generic_template) {
                        GenericConstraintRelation relation =
                            generic_method_constraints_relation(required, implementation);
                        locate(class_type->name);
                        if (relation == GENERIC_CONSTRAINTS_INCOMPATIBLE)
                            fail("method '%s' has constraints incompatible with interface '%s'",
                                 required->name.text, link->type->name.text);
                        if (relation == GENERIC_CONSTRAINTS_UNKNOWN)
                            fail("cannot prove method '%s' accepts all constraints of interface '%s'",
                                 required->name.text, link->type->name.text);
                    }
                }
                if ((!implementation || implementation->abstract_method) && !class_type->abstract_class)
                    fail("class '%s' must implement '%s.%s'", class_type->name.text,
                         link->type->name.text, required->name.text);
            }
        }
    }
}

static void validate_structs(void) {
    StructType **tail = &struct_layouts;
    size_t remaining = 0;
    while (*tail)
        tail = &(*tail)->layout_next;
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (structure->ordered)
            continue;
        locate(structure->name);
        if (!structure->defined && find_class(structure->name))
            fail("catch type '%s' is not an exception", structure->name.text);
        if (!structure->defined)
            fail("unknown struct '%s'", structure->name.text);
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
        if (find_class(structure->name) || generic_class_export(structure->name) >= 0 ||
            find_function(structure->name) ||
            equal(structure->name.text, "print"))
            fail("struct '%s' conflicts with another declaration", structure->name.text);
        if (structure->callable_type) {
            Type result = base_value_type(structure->callable_result);
            StructType *result_type = struct_for_type(result);
            if (structure->callable_result == WEAK && !structure->callable_result_class)
                structure->callable_result_class = require_class(structure->callable_result_class_name);
            if (structure->callable_result != VOID &&
                structure->callable_result != WEAK &&
                (result < INTEGER ||
                 (result > TEXT && !result_type) ||
                 (result_type && result_type->exception_type)))
                fail("callable '%s' must return void or a value type",
                     structure->name.text);
            for (CallableParameter *parameter = structure->callable_parameters;
                 parameter; parameter = parameter->next) {
                if (parameter->type == WEAK) {
                    parameter->class_type = reference_class(parameter->class_name, LIST_NONE);
                    require_visible(parameter->class_name, parameter->class_type->exported);
                } else {
                    StructType *parameter_type = struct_for_type(base_value_type(parameter->type));
                    Type type = base_value_type(parameter->type);
                    if (type < INTEGER ||
                        (type > TEXT && !parameter_type) ||
                        (parameter_type && parameter_type->exception_type))
                        fail("callable '%s' parameters must be value types or weak object references",
                             structure->name.text);
                }
            }
            remaining++;
            continue;
        }
        for (Binding *field = structure->fields; field; field = field->next) {
            Type type = base_value_type(field->type);
            StructType *field_type = struct_for_type(type);
            if (structure->exception_type && type >= FIRST_STRUCT &&
                (!field_type || !field_type->enum_type))
                fail("exception field '%s' must be a primitive, string, or enum value", field->name);
            if (!structure->exception_type && field_type && field_type->exception_type)
                fail("exception values cannot be stored in fields");
            if (type < INTEGER || (type > TEXT && type < FIRST_STRUCT))
                fail("struct field '%s' requires a primitive, string, supported nullable, or struct value",
                     field->name);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            locate(method->name);
            if (find_struct_method(structure, method->name.text) != method)
                fail("duplicate method '%s'", method->name.text);
            for (Binding *field = structure->fields; field; field = field->next)
                if (equal(field->name, method->name.text))
                    fail("method '%s' conflicts with a field", method->name.text);
            validate_parameters(method);
        }
        if (structure->enum_type && structure->fields)
            fail("enum '%s' cannot have instance fields", structure->name.text);
        if (structure->constructor)
            validate_parameters(structure->constructor);
        remaining++;
    }
    while (remaining) {
        size_t before = remaining;
        for (StructType *structure = structs; structure; structure = structure->next) {
            if (structure->ordered)
                continue;
            int unresolved = 0;
            for (Binding *field = structure->fields; field; field = field->next) {
                StructType *dependency = struct_for_type(base_value_type(field->type));
                if (dependency && !dependency->ordered) {
                    unresolved = 1;
                    break;
                }
            }
            if (!unresolved && structure->callable_type) {
                StructType *dependency = struct_for_type(base_value_type(structure->callable_result));
                if (dependency && !dependency->ordered)
                    unresolved = 1;
                for (CallableParameter *parameter = structure->callable_parameters;
                     !unresolved && parameter; parameter = parameter->next) {
                    dependency = struct_for_type(base_value_type(parameter->type));
                    if (dependency && !dependency->ordered)
                        unresolved = 1;
                }
            }
            if (!unresolved) {
                for (Binding *member = structure->fields; member; member = member->next) {
                    StructType *nested = struct_for_type(base_value_type(member->type));
                    if (base_value_type(member->type) == TEXT || (nested && nested->managed))
                        structure->managed = 1;
                }
                if (structure->enum_type)
                    structure->managed = 0;
                if (structure->callable_type)
                    structure->managed = 1;
                if (structure->managed && structure->unmanaged_use.text) {
                    locate(structure->unmanaged_use);
                    fail("generic type argument '%s' must be an unmanaged value", structure->name.text);
                }
                if (structure->hashable_use.text && !map_key_supported(structure->type)) {
                    locate(structure->hashable_use);
                    fail("generic type argument '%s' must be a hashable type", structure->name.text);
                }
                structure->ordered = 1;
                *tail = structure;
                tail = &structure->layout_next;
                remaining--;
            }
        }
        if (remaining == before) {
            for (StructType *structure = structs; structure; structure = structure->next) {
                if (!structure->ordered) {
                    locate(structure->name);
                    fail("recursive inline struct '%s'", structure->name.text);
                }
            }
        }
    }
}

static int rooted_in_this(Expression *e) {
    while (e && e->kind == FIELD)
        e = e->left;
    return e && e->kind == VARIABLE && equal(e->token.text, "this");
}

static StructType *receiver_path(StructType *owner, Expression *e) {
    if (e->kind == VARIABLE && equal(e->token.text, "this"))
        return owner;
    if (e->kind == FIELD) {
        StructType *parent = receiver_path(owner, e->left);
        if (parent)
            for (Binding *field = parent->fields; field; field = field->next)
                if (equal(field->name, e->token.text))
                    return struct_for_type(field->type);
    }
    return NULL;
}

static int body_mutates(StructType *owner, Statement *s);

static int expression_mutates(StructType *owner, Expression *e) {
    if (!e)
        return 0;
    if (e->kind == METHOD) {
        StructType *receiver = receiver_path(owner, e->left);
        Function *method = receiver ? find_struct_method(receiver, e->token.text) : NULL;
        if (method && method->mutates_receiver)
            return 1;
    }
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        if (expression_mutates(owner, arg))
            return 1;
    for (SwitchArm *arm = e->switch_arms; arm; arm = arm->next)
        if (expression_mutates(owner, arm->result) || body_mutates(owner, arm->body))
            return 1;
    return expression_mutates(owner, e->left) || expression_mutates(owner, e->right) ||
           expression_mutates(owner, e->named_value);
}

static int body_mutates(StructType *owner, Statement *s) {
    for (; s; s = s->next) {
        if ((s->kind == ASSIGN && rooted_in_this(s->destination)) ||
            expression_mutates(owner, s->destination) || expression_mutates(owner, s->value) ||
            body_mutates(owner, s->body) || body_mutates(owner, s->alternative) ||
            body_mutates(owner, s->finally_body))
            return 1;
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            if (expression_mutates(owner, arm->result) || body_mutates(owner, arm->body))
                return 1;
        for (CatchClause *clause = s->catches; clause; clause = clause->next)
            if (body_mutates(owner, clause->body))
                return 1;
    }
    return 0;
}

static void infer_struct_mutation(void) {
    int changed;
    do {
        changed = 0;
        for (StructType *structure = structs; structure; structure = structure->next)
            for (Function *method = structure->methods; method; method = method->next)
                if (!method->mutates_receiver && body_mutates(structure, method->body)) {
                    method->mutates_receiver = 1;
                    changed = 1;
                }
    } while (changed);
}

void validate_late_generic_structs(void) {
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (!structure->ordered) {
            validate_structs();
            infer_struct_mutation();
            break;
        }
    }
}

void validate_specialization_types(void) {
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (!structure->defined) {
            locate(structure->name);
            fail("unknown struct '%s'", structure->name.text);
        }
        if (structure->external_use.text)
            require_visible(structure->external_use, structure->exported);
    }
    for (MapType *type = map_types; type; type = type->next) {
        if (type->key == WEAK || type->key == EMBEDDED) {
            type->key_referent = require_class(type->key_referent_name);
            if (type->key == EMBEDDED && type->key_referent->interface_type)
                fail("an embedded collection key requires a class type");
        } else if (!map_key_supported(type->key)) {
            locate(type->declaration);
            if (type->value == VOID)
                fail("type '%s' is not a supported set element", type_name(type->key));
            fail("type '%s' is not a supported map key", type_name(type->key));
        }
        if (type->value == WEAK || type->value == EMBEDDED)
            type->referent = require_class(type->referent_name);
        if (type->value == EMBEDDED && type->referent->interface_type)
            fail("an embedded map requires a class value type");
    }
}

static void validate_class_members(Class *class_type) {
    locate(class_type->name);
    if (find_class(class_type->name) != class_type)
        fail("duplicate class '%s'", class_type->name.text);
    if (class_type->base_name.text) {
        class_type->base = require_class(class_type->base_name);
        if (class_type->base->interface_type)
            fail("extends requires a base class");
        Class *slow = class_type, *fast = class_type;
        do {
            slow = slow ? slow->base : NULL;
            fast = fast && fast->base ? fast->base->base : NULL;
            if (slow && slow == fast) {
                locate(class_type->name);
                fail("inheritance cycle involving '%s'", class_type->name.text);
            }
        } while (slow && fast);
    }
    for (InterfaceLink *link = class_type->interfaces; link; link = link->next) {
        link->type = require_class(link->name);
        locate(link->name);
        if (!link->type->interface_type)
            fail("implements requires an interface");
        for (InterfaceLink *previous = class_type->interfaces; previous != link; previous = previous->next)
            if (previous->type == link->type)
                fail("duplicate interface '%s'", link->name.text);
    }
    for (Binding *field = class_type->fields; field; field = field->next) {
        StructType *field_type = struct_for_type(base_value_type(field->type));
        if (field_type && field_type->exception_type)
            fail("exception values cannot be stored in fields");
        field->declaring_class = class_type;
        if (field->type == EMBEDDED && field->class_name.generic_type && !field->list_type) {
            StructType *signature = find_struct(field->class_name);
            if (signature && signature->callable_type)
                field->callable_signature = signature;
        }
        if ((field->type == WEAK || field->type == EMBEDDED) &&
            !field->class_type && !field->callable_signature)
            field->class_type = reference_class(field->class_name, field->list_type);
        if (field->class_type && field->class_type->interface_type &&
            field->type == EMBEDDED && !field->list_type)
            fail("interface references must be weak");
    }
    for (Binding *field = class_type->static_fields; field; field = field->next) {
        StructType *field_type = struct_for_type(base_value_type(field->type));
        if (field_type && field_type->exception_type)
            fail("exception values cannot be stored in static properties");
        field->declaring_class = class_type;
        if ((field->type == WEAK || field->type == OBJECT) && !field->class_type)
            field->class_type = reference_class(field->class_name, field->list_type);
        if (field->type == OBJECT) {
            Expression *initial = field->initializer;
            Class *initial_class;
            if (!initial || initial->kind != NEW_OBJECT)
                fail("static strong property '%s' requires a constructor", field->name);
            initial_class = reference_class(initial->token, initial->list_type);
            if (initial->list_type != field->list_type ||
                (field->list_type ? initial_class != field->class_type :
                 !is_subclass(initial_class, field->class_type)))
                fail("static strong property '%s' requires a matching constructor", field->name);
            if (!field->list_type)
                require_concrete(initial_class);
        }
        if (field->type == WEAK && field->initializer &&
            !(field->initializer->kind == LITERAL &&
              equal(field->initializer->token.text, "null"))) {
            Binding *source = object_binding_expected(field->initializer, field->class_type);
            if (source->list_type != field->list_type ||
                (field->list_type ? source->class_type != field->class_type :
                 !source->class_type || !field->class_type ||
                 (!is_subclass(source->class_type, field->class_type) &&
                  !(field->class_type->interface_type &&
                    implements_interface(source->class_type, field->class_type)))))
                fail("static weak property '%s' requires a compatible object reference", field->name);
        }
    }
    for (Function *method = class_type->methods; method; method = method->next) {
        locate(method->name);
        if (find_own_method(class_type, method->name.text) != method)
            fail("duplicate method '%s'", method->name.text);
        for (Binding *field = class_type->fields; field; field = field->next)
            if (equal(field->name, method->name.text))
                fail("method '%s' conflicts with a field", method->name.text);
        for (Binding *field = class_type->static_fields; field; field = field->next)
            if (equal(field->name, method->name.text))
                fail("method '%s' conflicts with a property", method->name.text);
        validate_parameters(method);
    }
    if (class_type->constructor) {
        locate(class_type->constructor->name);
        validate_parameters(class_type->constructor);
    }
}

void validate_late_generic_classes(void) {
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        if (!class_type->generic_instance || class_type->ordered)
            continue;
        validate_class_members(class_type);
    }
    Class *pending = NULL, **pending_tail = &pending, **tail = &classes;
    while (*tail) {
        Class *class_type = *tail;
        if (!class_type->generic_instance || class_type->ordered) {
            tail = &class_type->next;
            continue;
        }
        *tail = class_type->next;
        class_type->next = NULL;
        *pending_tail = class_type;
        pending_tail = &class_type->next;
    }
    while (pending) {
        int progress = 0;
        for (Class **link = &pending; *link;) {
            Class *class_type = *link;
            if (class_type->base && !class_type->base->ordered) {
                link = &class_type->next;
                continue;
            }
            *link = class_type->next;
            class_type->next = NULL;
            validate_inheritance(class_type);
            validate_contracts(class_type);
            class_type->ordered = 1;
            *tail = class_type;
            tail = &class_type->next;
            progress = 1;
        }
        if (!progress) {
            locate(pending->name);
            fail("inheritance cycle involving '%s'", pending->name.text);
        }
    }
    validate_late_generic_structs();
    validate_generic_constraints();
}

static int same_external_signature(Function *left, Function *right) {
    Binding *a = left->parameters, *b = right->parameters;
    if (left->external_result != right->external_result)
        return 0;
    for (; a && b; a = a->next, b = b->next)
        if (a->type != b->type)
            return 0;
    return !a && !b;
}

void validate_functions(int require_main) {
    validate_structs();
    validate_specialization_types();
    infer_struct_mutation();
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_class_members(class_type);
    validate_late_generic_structs();
    validate_generic_constraints();
    order_classes();
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_inheritance(class_type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        validate_contracts(class_type);
    if (require_main && !find_function((Token){NAME, "main", 1, NULL}))
        fail("a runnable program requires void main()");
    for (Function *function = functions; function; function = function->next) {
        locate(function->name);
        if (function->external) {
            if (equal(function->name.text, "main"))
                fail("entry point 'main' cannot be external");
            if (generic_function_export(function->name) >= 0)
                fail("external function '%s' cannot be overloaded", function->name.text);
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                for (Binding *previous = function->parameters; previous != parameter; previous = previous->next)
                    if (equal(parameter->name, previous->name))
                        fail("duplicate parameter '%s'", parameter->name);
        }
        for (Function *other = functions; other != function; other = other->next) {
            if (other->specialization_id || function->specialization_id ||
                !equal(function->name.text, other->name.text) ||
                (!function->external && !other->external))
                continue;
            if (token_module(function->name) == token_module(other->name))
                fail("external function '%s' cannot be overloaded or redeclared in the same module",
                     function->name.text);
            if (function->external && other->external && !same_external_signature(function, other))
                fail("conflicting external declarations for '%s'", function->name.text);
        }
        if (equal(function->name.text, "print"))
            fail("reserved function name '%s'", function->name.text);
        if (!function->specialization_id &&
            find_function_with_arity(function->name, parameter_count(function)) != function)
            fail("duplicate function '%s' with %u parameters", function->name.text,
                 parameter_count(function));
        if (equal(function->name.text, "main")) {
            if (token_module(function->name) != entry_module)
                fail("main may only be declared in the entry module");
            if (function->type != VOID || function->parameters)
                fail("entry point must be void main()");
        }
        validate_parameters(function);
    }
}
