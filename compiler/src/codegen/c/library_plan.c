#include "library_plan.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_functions.h"
#include "emit_c_values.h"
#include <string.h>

/* Naming, export selection and ABI shape are target facts, shared by
   namespace planning and both output consumers. All storage is invocation-owned. */
int library_export(Function *function) {
    return function->c_export &&
           (!meo_context->entry_module || !meo_context->entry_module->package ||
            (function->name.unit && function->name.unit->package == meo_context->entry_module->package));
}

int library_buffer_parameter(Binding *parameter) {
    return parameter->type == OBJECT && parameter->runtime_type == RT_NATIVE_BUFFER;
}

int library_array_parameter(Binding *parameter) {
    return parameter->library_array != 0;
}

int library_array_copyback(Binding *parameter) {
    return parameter->library_array == 2;
}

int library_array_output(Binding *parameter) {
    return parameter->library_array == 3;
}

Type library_array_element(Binding *parameter) {
    if (nested_list(parameter->list_type))
        return list_element_type(nested_list_child(parameter->list_type));
    return list_element_type(parameter->list_type);
}

int library_nested_array(Binding *parameter) {
    return (parameter->library_array == 1 || parameter->library_array == 3) &&
           nested_list(parameter->list_type) &&
           !weak_list(parameter->list_type) &&
           value_list(nested_list_child(parameter->list_type)) &&
           list_element_type(nested_list_child(parameter->list_type)) == TYPE_INT32;
}

int library_general_list(int tag) {
    return value_list(tag) && (has_nullable_storage(list_element_type(tag)) ||
                                      emit_c_managed_struct(list_element_type(tag)));
}

int library_collection_adapter(Binding *parameter) {
    int tag = parameter->list_type;
    return value_list(tag) ? library_general_list(tag) : !library_nested_array(parameter);
}

int library_collection_input(Binding *parameter) {
    return (parameter->library_array == 1 || library_array_copyback(parameter)) &&
           library_collection_adapter(parameter);
}

int library_collection_copyback(Binding *parameter) {
    return library_array_copyback(parameter) && library_collection_input(parameter);
}

int library_has_copyback_plan(Function *function) {
    for (Binding *p = function->parameters; p; p = p->next)
        if (library_collection_copyback(p))
            return 1;
    return 0;
}

int library_collection_output(Binding *parameter) {
    return library_array_output(parameter) &&
           library_collection_adapter(parameter);
}

int library_input_child(int tag) {
    return map_or_set_tag(tag) ? map_type(tag)->value_collection : nested_list_child(tag);
}

int library_collection_contains(int tag, int (*matches)(Type)) {
    for (; tag; tag = library_input_child(tag)) {
        if (map_or_set_tag(tag)) {
            MapType *map = map_type(tag);
            if (matches(map->key) || matches(map->value))
                return 1;
        } else if (value_list(tag) && matches(list_element_type(tag)))
            return 1;
    }
    return 0;
}

int library_has_nested_array(void) {
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function))
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_nested_array(parameter))
                    return 1;
    return 0;
}

int library_abi_version(void) {
    for (Function *f = meo_context->functions; f; f = f->next)
        if (library_export(f) && library_has_copyback_plan(f))
            return 0x00020009;
    int values = 0;
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next) {
        if (!library_struct_is_public(s))
            continue;
        if (s->enum_type)
            values = 1;
        for (Binding *f = s->fields; f; f = f->next) {
            if (f->type == EMBEDDED && library_collection_contains(f->list_type, has_nullable_storage))
                return 0x00020008;
            if (has_nullable_storage(f->type) ||
                (f->type == EMBEDDED && library_collection_contains(f->list_type, emit_c_managed_struct)))
                values = 1;
        }
    }
    for (Function *f = meo_context->functions; f; f = f->next)
        if (library_export(f))
            for (Binding *p = f->parameters; p; p = p->next) {
                if (!library_array_parameter(p))
                    continue;
                if (library_collection_contains(p->list_type, has_nullable_storage))
                    return 0x00020008;
                if (library_collection_contains(p->list_type, emit_c_managed_struct))
                    values = 1;
            }
    if (values)
        return 0x00020007;
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function)) {
            if (emit_c_managed_struct(function->type))
                return 0x00020006;
            for (Binding *p = function->parameters; p; p = p->next)
                if (emit_c_managed_struct(p->type))
                    return 0x00020006;
        }
    int inputs = 0;
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function)) {
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_collection_output(parameter))
                    return 0x00020005;
                else if (library_collection_input(parameter))
                    inputs = 1;
        }
    if (inputs)
        return 0x00020004;
    return library_has_nested_array() ? 0x00020003 :
           library_has_string_array() ? 0x00020002 : 0x00020001;
}

int library_has_string_array(void) {
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function)) {
            if (emit_c_managed_struct(function->type))
                return 1;
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (emit_c_managed_struct(parameter->type) ||
                    (library_array_parameter(parameter) && library_collection_contains(parameter->list_type, emit_c_managed_value)))
                    return 1;
        }
    return 0;
}

const char *library_scalar_type(Type type, int header) {
    return type == BOOL ? (header ? "meo_bool" : "_Bool") : emit_c_type(type);
}

const char *library_nested_row_type_name(int header) {
    (void)header;
    return emit_c_format("%slist_int32_view", library_prefix());
}

const char *library_nested_array_helper_name(void) {
    const char *name = "meo_library_nested_int32_array_copy";
    for (;;) {
        int conflict = 0;
        for (Function *function = meo_context->functions; function; function = function->next)
            if (function->external && equal(native_symbol(function), name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

const char *library_array_type_name(Type type, int header) {
    StructType *structure = struct_for_type(type);
    const char *element = structure ?
            library_struct_type(structure) : type_name(type);
    (void)header;
    return emit_c_format("%sarray_%s", library_prefix(), element);
}

const char *library_plan_collection_leaf_name(Type type) {
    if (has_nullable_storage(type))
        return emit_c_format("nullable_%s", library_plan_collection_leaf_name(base_value_type(type)));
    StructType *structure = struct_for_type(type);
    return structure ? library_struct_type(structure) : type_name(type);
}

const char *library_plan_collection_shape(int tag) {
    if (map_or_set_tag(tag)) {
        MapType *map = map_type(tag);
        const char *key = library_plan_collection_leaf_name(map->key);
        if (map->value == VOID)
            return emit_c_format("set_%s", key);
        return emit_c_format("map_%s_%s", key, map->value_collection ?
                library_plan_collection_shape(map->value_collection) : library_plan_collection_leaf_name(map->value));
    }
    return emit_c_format("list_%s", nested_list(tag) ? library_plan_collection_shape(nested_list_child(tag)) :
                         library_plan_collection_leaf_name(list_element_type(tag)));
}

const char *library_array_type_name_for(Binding *parameter, int header) {
    if (library_collection_output(parameter))
        return emit_c_format("%sarray_%s", library_prefix(), library_plan_collection_shape(parameter->list_type));
    if (library_nested_array(parameter))
        return emit_c_format("%sarray_list_int32", library_prefix());
    return library_array_type_name(library_array_element(parameter), header);
}

const char *library_array_release_name(Type type, int header) {
    StructType *structure = struct_for_type(type);
    const char *element = structure ?
            library_struct_type(structure) : type_name(type);
    (void)header;
    return emit_c_format("%sarray_release_%s", library_prefix(), element);
}

const char *library_array_release_name_for(Binding *parameter, int header) {
    if (library_collection_output(parameter))
        return emit_c_format("%sarray_release_%s", library_prefix(), library_plan_collection_shape(parameter->list_type));
    if (library_nested_array(parameter))
        return emit_c_format("%sarray_release_list_int32", library_prefix());
    return library_array_release_name(library_array_element(parameter), header);
}

int library_array_registry_type(Binding *parameter) {
    if (library_collection_output(parameter))
        return map_or_set_tag(parameter->list_type) ? parameter->list_type : 0x20000000 + parameter->list_type;
    return library_nested_array(parameter) ? TYPE_INT32 + 0x40000000 :
                                             library_array_element(parameter);
}

int library_same_array_output(Binding *left, Binding *right) {
    return left->list_type == right->list_type;
}

int library_first_array_output(Function *target, Binding *wanted) {
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
            if (function == target && parameter == wanted)
                return 1;
            if (library_array_output(parameter) &&
                library_same_array_output(parameter, wanted))
                return 0;
        }
    }
    return 0;
}

const char *library_struct_type(StructType *structure) {
    Module *module = structure->module;
    const char *package = meo_context->entry_module ? meo_context->entry_module->name : "";
    const char *module_name = module ? module->name : "";
    const char *identity = emit_c_format("%s_m%s_s%s",
            emit_c_name("meo_t", package), emit_c_name("", module_name),
            emit_c_name("", structure->name.text));
    /* Different package scopes can contain the same module name, through
       separate dependency paths. Disambiguate those rare cases as well. */
    for (StructType *other = meo_context->structs; other; other = other->next)
        if (other != structure && other->module != module &&
            other->module && module && equal(other->module->name, module_name) &&
            equal(other->name.text, structure->name.text))
            return emit_c_format("%s_scope%u", identity, module->scope_id);
    return identity;
}

/* Header typedef spellings are public. Only the image shares C's ordinary
   identifier namespace with native declarations. */
const char *library_image_struct_type(StructType *structure) {
    const char *name = library_struct_type(structure);
    for (;;) {
        int conflict = 0;
        for (Function *function = meo_context->functions; function; function = function->next)
            if (function->external && equal(native_symbol(function), name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

const char *library_struct_helper(StructType *structure, const char *suffix) {
    /* Public exports always start with meo_p<length>_.  Keep private helpers
       outside that namespace, regardless of the user's export names. */
    const char *name = emit_c_format("meo_library_%s_%s", suffix,
                                     library_struct_type(structure));
    for (;;) {
        int conflict = 0;
        for (Function *function = meo_context->functions; function; function = function->next)
            if (function->external && equal(native_symbol(function), name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

int library_type_contains_struct(Type type, StructType *wanted) {
    StructType *structure = struct_for_type(base_value_type(type));
    if (!structure)
        return 0;
    if (structure == wanted)
        return 1;
    for (Binding *field = structure->fields; field; field = field->next)
        if (library_type_contains_struct(field->type, wanted) ||
            (field->type == EMBEDDED && library_input_contains_struct(field->list_type, wanted)))
            return 1;
    return 0;
}

int library_input_contains_struct(int tag, StructType *wanted) {
    for (; tag; tag = library_input_child(tag)) {
        if (map_or_set_tag(tag)) {
            MapType *map = map_type(tag);
            if (library_type_contains_struct(map->key, wanted) ||
                library_type_contains_struct(map->value, wanted))
                return 1;
        } else if (value_list(tag) &&
                   library_type_contains_struct(list_element_type(tag), wanted))
            return 1;
    }
    return 0;
}

int library_struct_is_public(StructType *wanted) {
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        if (library_type_contains_struct(function->type, wanted))
            return 1;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            if ((library_array_parameter(parameter) &&
                 library_input_contains_struct(parameter->list_type, wanted)) ||
                library_type_contains_struct(parameter->type, wanted))
                return 1;
    }
    return 0;
}

const char *library_legacy_struct_type(StructType *structure) {
    /* Keep early typedef spellings when they are unambiguous. They cannot be
       emitted when they would hide a function or another module's type. */
    for (const unsigned char *p = (const unsigned char *)structure->name.text; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_'))
            return NULL;
    const char *name = emit_c_format("%sstruct_%s", library_prefix(), structure->name.text);
    for (StructType *other = meo_context->structs; other; other = other->next)
        if (other != structure && library_struct_is_public(other) &&
            equal(other->name.text, structure->name.text))
            return NULL;
    for (Function *function = meo_context->functions; function; function = function->next)
        if ((library_export(function) &&
             equal(emit_c_format("%s%s", library_prefix(), function->name.text), name)) ||
            (function->external && equal(native_symbol(function), name)))
            return NULL;
    return name;
}

const char *library_array_element_c_type(Type type, int header) {
    if (has_nullable_storage(type))
        return emit_c_format("meo_n%s%s", library_prefix() + strlen("meo_p"),
                             library_plan_collection_leaf_name(base_value_type(type)));
    StructType *structure = struct_for_type(type);
    if (type == TEXT)
        return header ? "meo_string_view" : "MeoLibraryStringView";
    return structure ? (header ? library_struct_type(structure) :
                                  library_image_struct_type(structure)) :
                       library_scalar_type(type, header);
}

const char *library_struct_field_type(Binding *field, int header) {
    if (has_nullable_storage(field->type))
        return emit_c_format("struct { %s present; %s value; }", library_scalar_type(BOOL, header),
                             library_scalar_type(base_value_type(field->type), header));
    return library_array_element_c_type(field->type, header);
}

const char *library_prefix(void) {
    const unsigned char *name = (const unsigned char *)(meo_context->entry_module ? meo_context->entry_module->name : "");
    const char *encoded = "";
    size_t length = 0;
    for (const unsigned char *p = name; *p; ++p, ++length) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9'))
            encoded = emit_c_format("%s%c", encoded, *p);
        else
            encoded = emit_c_format("%s_%02x", encoded, (unsigned)*p);
    }
    return emit_c_format("meo_p%zu_%s_", length, encoded);
}

const char *library_ranges_overlap_name(void) {
    const char *name = "meo_library_ranges_overlap";
    for (;;) {
        int conflict = 0;
        for (Function *function = meo_context->functions; function; function = function->next)
            if (function->external && equal(native_symbol(function), name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

const char *library_plan_input_name(Function *function, unsigned index, unsigned depth) {
    return emit_c_format("meo_i%s%u_%u_%s", library_prefix() + strlen("meo_p"),
                         index, depth, function->name.text);
}

const char *library_plan_input_item_type(int tag, const char *name, int header) {
    if (map_or_set_tag(tag) && map_type(tag)->value != VOID)
        return emit_c_format("%s_pair", name);
    if (library_input_child(tag))
        return emit_c_format("%s_view", name);
    return library_array_element_c_type(map_or_set_tag(tag) ? map_type(tag)->key : list_element_type(tag), header);
}

const char *library_plan_output_prefix_for(Binding *parameter) {
    return emit_c_format("meo_o%s%s", library_prefix() + strlen("meo_p"),
                         library_plan_collection_shape(parameter->list_type));
}

const char *library_plan_managed_field_prefix(StructType *s, Binding *field) {
    return emit_c_format("%s_%s", library_struct_type(s), emit_c_name("f", field->name));
}

const char *library_plan_managed_result_type(StructType *s) {
    return emit_c_format("%s_owned", library_struct_type(s));
}

const char *library_plan_managed_release_name(StructType *s) {
    return emit_c_format("%sstruct_release_%s", library_prefix(), library_struct_type(s));
}

int library_plan_managed_result_exported(StructType *s) {
    for (Function *f = meo_context->functions; f; f = f->next)
        if (library_export(f) && f->type == s->type)
            return 1;
    return 0;
}

/* The plan is validated after semantic/effect sealing, before a writer runs.
   Naming helpers are the same functions consumed by header and image emission. */
static void plan_collection_namespace(Function *function, unsigned index, unsigned depth,
        int tag, const char *output_prefix, int both, int mutable) {
    const char *name = output_prefix ? emit_c_format("%s_%u", output_prefix, depth) :
                                      library_plan_input_name(function, index, depth);
    const char *item = library_plan_input_item_type(tag, name, 0);
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    int pair = map && map->value != VOID;
    int child = library_input_child(tag);
        for (Function *external = meo_context->functions; external; external = external->next)
            if (external->external &&
                ((pair && equal(native_symbol(external), item)) ||
                 (child && equal(native_symbol(external), emit_c_format("%s_view", name))) ||
                 (mutable && (equal(native_symbol(external), emit_c_format("%s_ranges", name)) ||
                              equal(native_symbol(external), emit_c_format("%s_stage", name)))) ||
                 (output_prefix && equal(native_symbol(external), emit_c_format("%s_pack", name))) ||
                 ((!output_prefix || both) && (equal(native_symbol(external), emit_c_format("%s_valid", name)) ||
                                      equal(native_symbol(external), emit_c_format("%s_copy", name)))))) {
                locate(external->name);
                fail("external declaration conflicts with a C collection descriptor or helper");
            }

    if (child) plan_collection_namespace(function, index, depth+1, child, output_prefix, both, mutable);
}

void plan_c_library_namespace(int standalone) {
    const char *prefix = library_prefix();
    if (standalone) {
        for (Function *function = meo_context->functions; function; function = function->next) {
            if (!function->external && emit_c_is_entry(function)) {
                locate(function->name);
                fail("standalone C libraries cannot define main");
            }
            if (function->external &&
                (equal(native_symbol(function), emit_c_format("%scontext_create", prefix)) ||
                 equal(native_symbol(function), emit_c_format("%scontext_destroy", prefix)) ||
                 equal(native_symbol(function), emit_c_format("%slast_error", prefix)) ||
                 equal(native_symbol(function), emit_c_format("%slast_error_message", prefix)) ||
                 equal(native_symbol(function), emit_c_format("%sabi_version", prefix)) ||
                 equal(native_symbol(function), emit_c_format("%sbuffer_release", prefix)))) {
                locate(function->name);
                fail("external declaration conflicts with a C library lifecycle export");
            }
            if (!library_export(function))
                continue;
            const char *name = emit_c_format("%s%s", prefix, function->name.text);
            for (Function *owner = meo_context->functions; owner; owner = owner->next)
                if (library_export(owner)) {
                    for (Binding *parameter = owner->parameters; parameter; parameter = parameter->next) {
                        if (library_nested_array(parameter)) {
                            const char *row_type = library_nested_row_type_name(1);
                            if (equal(name, row_type)) {
                                locate(function->name);
                                fail("C export '%s' conflicts with a nested array row descriptor", name);
                            }
                            for (Function *external = meo_context->functions; external; external = external->next)
                                if (external->external && equal(native_symbol(external), row_type)) {
                                    locate(function->name);
                                    fail("external declaration conflicts with a nested array row descriptor");
                                }
                        }
                        if (library_array_output(parameter)) {
                            const char *array_type = library_array_type_name_for(parameter, 1);
                            if (equal(name, array_type)) {
                                locate(function->name);
                                fail("C export '%s' conflicts with a typed array descriptor", name);
                            }
                            for (Function *external = meo_context->functions; external; external = external->next)
                                if (external->external && equal(native_symbol(external), array_type)) {
                                    locate(function->name);
                                    fail("external declaration conflicts with a typed array descriptor");
                                }
                            const char *release = library_array_release_name_for(parameter, 1);
                            if (equal(name, release)) {
                                locate(function->name);
                                fail("C export '%s' conflicts with a typed array release export", name);
                            }
                            for (Function *external = meo_context->functions; external; external = external->next)
                                if (external->external && equal(native_symbol(external), release)) {
                                    locate(function->name);
                                    fail("external declaration conflicts with a typed array release export");
                                }
                        }
                    }
                }
            for (Function *other = meo_context->functions; other != function; other = other->next)
                if (library_export(other) && equal(function->name.text, other->name.text)) {
                    locate(function->name);
                    fail("duplicate C export '%s'", name);
                }
            for (Function *other = meo_context->functions; other; other = other->next)
                if (other->external && equal(name, native_symbol(other))) {
                    locate(function->name);
                    fail("C export '%s' conflicts with an external declaration", name);
                }
        }

    }
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!library_export(function)) continue;
        unsigned index = 0;
        for (Binding *p = function->parameters; p; p = p->next, ++index) {
            if (library_collection_input(p))
                plan_collection_namespace(function, index, 0, p->list_type, NULL, 0, library_array_copyback(p));
            if (library_collection_output(p))
                plan_collection_namespace(NULL, 0, 0, p->list_type, library_plan_output_prefix_for(p), 0, 0);
        }
    }
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next) {
        if (!s->managed || !library_struct_is_public(s)) continue;
        for (Binding *f = s->fields; f; f = f->next)
            if (f->type == EMBEDDED)
                plan_collection_namespace(NULL, 0, 0, f->list_type, library_plan_managed_field_prefix(s, f), 1, 0);
        if (!library_plan_managed_result_exported(s)) continue;
        const char *owned = library_plan_managed_result_type(s);
        const char *release = library_plan_managed_release_name(s);
        for (Function *f = meo_context->functions; f; f = f->next)
            if ((library_export(f) && equal(emit_c_format("%s%s", library_prefix(), f->name.text), release)) ||
                (f->external && (equal(native_symbol(f), release) || equal(native_symbol(f), owned)))) {
                locate(f->name);
                fail("function declaration conflicts with a managed struct result or release");
            }

    }
    meo_context->library_namespace_planned = 1;
}
