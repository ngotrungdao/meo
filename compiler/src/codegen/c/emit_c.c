#include "compiler_internal.h"
#include "../../driver/common/source_build.h"
#include "emit_c_callable.h"
#include "emit_c_class.h"
#include "emit_c_dispatch.h"
#include "emit_c_functions.h"
#include "emit_c_lowering.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_runtime.h"
#include "emit_c_statics.h"
#include "emit_c_statements.h"
#include "emit_c_struct.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include "task_runtime.h"
#include "isolate_runtime.h"
#include "async_operation_runtime.h"
#include "retained_callback_runtime.h"
#include "async_stream_runtime.h"
#include "async_library_runtime.h"
#include "readiness_runtime.h"
#include "channel_runtime.h"
#include <string.h>

static const struct {
    const char *function_name;
    const char *bridge_name;
} ios_callbacks[] = {
    {"application_did_become_active", "vo4_ios_application_did_become_active"},
    {"application_will_resign_active", "vo4_ios_application_will_resign_active"},
    {"application_did_enter_background", "vo4_ios_application_did_enter_background"},
    {"application_will_enter_foreground", "vo4_ios_application_will_enter_foreground"},
    {"application_will_terminate", "vo4_ios_application_will_terminate"}
};

static void emit_ios_application_callbacks(FILE *output) {
    fputs("\n#ifdef VO4_IOS_APP\n", output);
    for (size_t i = 0; i < sizeof(ios_callbacks) / sizeof(ios_callbacks[0]); ++i) {
        fprintf(output, "void %s(void) {\n", ios_callbacks[i].bridge_name);
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (!function->external && !function->owner && !function->struct_owner &&
                token_module(function->name) == vo4_context->entry_module &&
                equal(function->name.text, ios_callbacks[i].function_name))
                fprintf(output, "    %s();\n", emit_c_function_name(function));
        fputs("}\n", output);
    }
    fputs("#endif\n", output);
}

static int library_export(Function *function) {
    return function->c_export &&
           (!vo4_context->entry_module || !vo4_context->entry_module->package ||
            (function->name.unit && function->name.unit->package == vo4_context->entry_module->package));
}

static int library_buffer_parameter(Binding *parameter) {
    return parameter->type == OBJECT && parameter->runtime_type == RT_NATIVE_BUFFER;
}

static int library_array_parameter(Binding *parameter) {
    return parameter->library_array != 0;
}

static int library_array_copyback(Binding *parameter) {
    return parameter->library_array == 2;
}

static int library_array_output(Binding *parameter) {
    return parameter->library_array == 3;
}

static Type library_array_element(Binding *parameter) {
    if (nested_list(parameter->list_type))
        return list_element_type(nested_list_child(parameter->list_type));
    return list_element_type(parameter->list_type);
}

static int library_nested_array(Binding *parameter) {
    return (parameter->library_array == 1 || parameter->library_array == 3) &&
           nested_list(parameter->list_type) &&
           !weak_list(parameter->list_type) &&
           value_list(nested_list_child(parameter->list_type)) &&
           list_element_type(nested_list_child(parameter->list_type)) == TYPE_INT32;
}

static int library_has_string_array(void);

static int library_general_list(int tag) {
    return value_list(tag) && (has_nullable_storage(list_element_type(tag)) ||
                                      emit_c_managed_struct(list_element_type(tag)));
}

static int library_collection_adapter(Binding *parameter) {
    int tag = parameter->list_type;
    return value_list(tag) ? library_general_list(tag) : !library_nested_array(parameter);
}

static int library_collection_input(Binding *parameter) {
    return (parameter->library_array == 1 || library_array_copyback(parameter)) &&
           library_collection_adapter(parameter);
}

static int library_collection_copyback(Binding *parameter) {
    return library_array_copyback(parameter) && library_collection_input(parameter);
}

static int library_has_copyback_plan(Function *function) {
    for (Binding *p = function->parameters; p; p = p->next)
        if (library_collection_copyback(p))
            return 1;
    return 0;
}

static int library_collection_output(Binding *parameter) {
    return library_array_output(parameter) &&
           library_collection_adapter(parameter);
}

static int library_input_child(int tag) {
    return map_or_set_tag(tag) ? map_type(tag)->value_collection : nested_list_child(tag);
}

static int library_collection_contains(int tag, int (*matches)(Type)) {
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

static int library_has_nested_array(void) {
    for (Function *function = vo4_context->functions; function; function = function->next)
        if (library_export(function))
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_nested_array(parameter))
                    return 1;
    return 0;
}

static int library_struct_is_public(StructType *wanted);

static int library_abi_version(void) {
    for (Function *f = vo4_context->functions; f; f = f->next)
        if (library_export(f) && library_has_copyback_plan(f))
            return 0x00020009;
    int values = 0;
    for (StructType *s = vo4_context->struct_layouts; s; s = s->layout_next) {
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
    for (Function *f = vo4_context->functions; f; f = f->next)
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
    for (Function *function = vo4_context->functions; function; function = function->next)
        if (library_export(function)) {
            if (emit_c_managed_struct(function->type))
                return 0x00020006;
            for (Binding *p = function->parameters; p; p = p->next)
                if (emit_c_managed_struct(p->type))
                    return 0x00020006;
        }
    int inputs = 0;
    for (Function *function = vo4_context->functions; function; function = function->next)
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

static int library_has_string_array(void) {
    for (Function *function = vo4_context->functions; function; function = function->next)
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

static void library_output_overlap_check(FILE *output, const char *left, const char *right) {
    fprintf(output, "    if ((uintptr_t)%s <= (uintptr_t)%s ?\n"
                    "        (uintptr_t)%s - (uintptr_t)%s < sizeof(*%s) :\n"
                    "        (uintptr_t)%s - (uintptr_t)%s < sizeof(*%s))\n"
                    "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
            left, right, right, left, left, left, right, right);
}

static const char *library_scalar_type(Type type, int header) {
    return type == BOOL ? (header ? "vo4_bool" : "_Bool") : emit_c_type(type);
}

static const char *library_prefix(void);
static const char *library_struct_type(StructType *structure);
static const char *library_array_element_c_type(Type type, int header);

static const char *library_nested_row_type_name(int header) {
    (void)header;
    return emit_c_format("%slist_int32_view", library_prefix());
}

static const char *library_nested_array_helper_name(void) {
    const char *name = "vo_library_nested_int32_array_copy";
    for (;;) {
        int conflict = 0;
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (function->external && equal(function->name.text, name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

static const char *library_array_type_name(Type type, int header) {
    StructType *structure = struct_for_type(type);
    const char *element = structure ?
            library_struct_type(structure) : type_name(type);
    (void)header;
    return emit_c_format("%sarray_%s", library_prefix(), element);
}

static const char *collection_leaf_name(Type type) {
    if (has_nullable_storage(type))
        return emit_c_format("nullable_%s", collection_leaf_name(base_value_type(type)));
    StructType *structure = struct_for_type(type);
    return structure ? library_struct_type(structure) : type_name(type);
}

static const char *collection_shape(int tag) {
    if (map_or_set_tag(tag)) {
        MapType *map = map_type(tag);
        const char *key = collection_leaf_name(map->key);
        if (map->value == VOID)
            return emit_c_format("set_%s", key);
        return emit_c_format("map_%s_%s", key, map->value_collection ?
                collection_shape(map->value_collection) : collection_leaf_name(map->value));
    }
    return emit_c_format("list_%s", nested_list(tag) ? collection_shape(nested_list_child(tag)) :
                         collection_leaf_name(list_element_type(tag)));
}

static const char *library_array_type_name_for(Binding *parameter, int header) {
    if (library_collection_output(parameter))
        return emit_c_format("%sarray_%s", library_prefix(), collection_shape(parameter->list_type));
    if (library_nested_array(parameter))
        return emit_c_format("%sarray_list_int32", library_prefix());
    return library_array_type_name(library_array_element(parameter), header);
}

static const char *library_array_release_name(Type type, int header) {
    StructType *structure = struct_for_type(type);
    const char *element = structure ?
            library_struct_type(structure) : type_name(type);
    (void)header;
    return emit_c_format("%sarray_release_%s", library_prefix(), element);
}

static const char *library_array_release_name_for(Binding *parameter, int header) {
    if (library_collection_output(parameter))
        return emit_c_format("%sarray_release_%s", library_prefix(), collection_shape(parameter->list_type));
    if (library_nested_array(parameter))
        return emit_c_format("%sarray_release_list_int32", library_prefix());
    return library_array_release_name(library_array_element(parameter), header);
}

static int library_array_registry_type(Binding *parameter) {
    if (library_collection_output(parameter))
        return map_or_set_tag(parameter->list_type) ? parameter->list_type : 0x20000000 + parameter->list_type;
    return library_nested_array(parameter) ? TYPE_INT32 + 0x40000000 :
                                             library_array_element(parameter);
}

static int library_same_array_output(Binding *left, Binding *right) {
    return left->list_type == right->list_type;
}

static int library_first_array_output(Function *target, Binding *wanted) {
    for (Function *function = vo4_context->functions; function; function = function->next) {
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

static void emit_collection_output(FILE *output, Binding *parameter, int header);

static void emit_library_array_types(FILE *output, int header) {
    int nested_rows_emitted = 0;
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
            if (!library_nested_array(parameter) || nested_rows_emitted)
                continue;
            fprintf(output, "typedef struct %s { const int32_t *data; size_t length; } %s;\n",
                    library_nested_row_type_name(header), library_nested_row_type_name(header));
            nested_rows_emitted = 1;
        }
    }
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
            if (!library_array_output(parameter) || !library_first_array_output(function, parameter))
                continue;
            if (library_collection_output(parameter))
                emit_collection_output(output, parameter, header);
            else if (library_nested_array(parameter))
                fprintf(output, "typedef struct %s { const %s *data; size_t length, element_size; uint64_t _token; } %s;\n",
                        library_array_type_name_for(parameter, header),
                        library_nested_row_type_name(header),
                        library_array_type_name_for(parameter, header));
            else
                fprintf(output, "typedef struct %s { %s *data; size_t length, element_size; uint64_t _token; } %s;\n",
                        library_array_type_name_for(parameter, header),
                        library_array_element_c_type(library_array_element(parameter), header),
                        library_array_type_name_for(parameter, header));
        }
    }
}

static const char *library_struct_type(StructType *structure) {
    Module *module = structure->module;
    const char *package = vo4_context->entry_module ? vo4_context->entry_module->name : "";
    const char *module_name = module ? module->name : "";
    const char *identity = emit_c_format("%s_m%s_s%s",
            emit_c_name("vo4_t", package), emit_c_name("", module_name),
            emit_c_name("", structure->name.text));
    /* Different package scopes can contain the same module name, through
       separate dependency paths. Disambiguate those rare cases as well. */
    for (StructType *other = vo4_context->structs; other; other = other->next)
        if (other != structure && other->module != module &&
            other->module && module && equal(other->module->name, module_name) &&
            equal(other->name.text, structure->name.text))
            return emit_c_format("%s_scope%u", identity, module->scope_id);
    return identity;
}

/* Header typedef spellings are public.  Only the image's translation unit
   shares C's ordinary identifier namespace with native declarations. */
static const char *library_image_struct_type(StructType *structure) {
    const char *name = library_struct_type(structure);
    for (;;) {
        int conflict = 0;
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (function->external && equal(function->name.text, name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

static const char *library_struct_helper(StructType *structure, const char *suffix) {
    /* Public exports always start with vo4_p<length>_.  Keep private helpers
       outside that namespace, regardless of the user's export names. */
    const char *name = emit_c_format("vo4_library_%s_%s", suffix,
                                     library_struct_type(structure));
    for (;;) {
        int conflict = 0;
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (function->external && equal(function->name.text, name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

static int library_input_contains_struct(int tag, StructType *wanted);

static int library_type_contains_struct(Type type, StructType *wanted) {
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

static int library_input_contains_struct(int tag, StructType *wanted) {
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

static int library_struct_is_public(StructType *wanted) {
    for (Function *function = vo4_context->functions; function; function = function->next) {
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

static const char *library_legacy_struct_type(StructType *structure) {
    /* Keep early typedef spellings when they are unambiguous. They cannot be
       emitted when they would hide a function or another module's type. */
    for (const unsigned char *p = (const unsigned char *)structure->name.text; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_'))
            return NULL;
    const char *name = emit_c_format("%sstruct_%s", library_prefix(), structure->name.text);
    for (StructType *other = vo4_context->structs; other; other = other->next)
        if (other != structure && library_struct_is_public(other) &&
            equal(other->name.text, structure->name.text))
            return NULL;
    for (Function *function = vo4_context->functions; function; function = function->next)
        if ((library_export(function) &&
             equal(emit_c_format("%s%s", library_prefix(), function->name.text), name)) ||
            (function->external && equal(function->name.text, name)))
            return NULL;
    return name;
}

static const char *library_array_element_c_type(Type type, int header) {
    if (has_nullable_storage(type))
        return emit_c_format("vo4_n%s%s", library_prefix() + strlen("vo4_p"),
                             collection_leaf_name(base_value_type(type)));
    StructType *structure = struct_for_type(type);
    if (type == TEXT)
        return "vo4_string_view";
    return structure ? (header ? library_struct_type(structure) :
                                  library_image_struct_type(structure)) :
                       library_scalar_type(type, header);
}

static const char *library_struct_field_type(Binding *field, int header) {
    if (has_nullable_storage(field->type))
        return emit_c_format("struct { %s present; %s value; }", library_scalar_type(BOOL, header),
                             library_scalar_type(base_value_type(field->type), header));
    return library_array_element_c_type(field->type, header);
}

static void emit_optional_copy(FILE *out, const char *dst, const char *src) {
    fprintf(out, "    %s.present = %s.present;\n"
                 "    %s.value = %s.present ? %s.value : 0;\n", dst, src, dst, src, src);
}

static void emit_library_struct_declarations(FILE *output, int header) {
    for (StructType *structure = vo4_context->struct_layouts; structure; structure = structure->layout_next) {
        if (structure->managed || !library_struct_is_public(structure))
            continue;
        const char *name = header ? library_struct_type(structure) : library_image_struct_type(structure);
        if (structure->enum_type) {
            fprintf(output, "typedef %s %s;\n", emit_c_enum_backing_type(structure->enum_backing), name);
            continue;
        }
        fprintf(output, "typedef struct %s {\n", name);
        for (Binding *field = structure->fields; field; field = field->next)
            fprintf(output, "    %s %s;\n", library_struct_field_type(field, header),
                    field->name);
        fprintf(output, "} %s;\n", name);
    }
    for (StructType *structure = vo4_context->struct_layouts; structure; structure = structure->layout_next) {
        if (structure->managed || !library_struct_is_public(structure))
            continue;
        const char *legacy = library_legacy_struct_type(structure);
        if (legacy)
            fprintf(output, "typedef %s %s;\n",
                    header ? library_struct_type(structure) : library_image_struct_type(structure), legacy);
    }
    if (header)
        return;
    for (StructType *structure = vo4_context->struct_layouts; structure; structure = structure->layout_next) {
        if (structure->managed || !library_struct_is_public(structure))
            continue;
        const char *internal = emit_c_type(structure->type);
        const char *public = library_image_struct_type(structure);
        const char *to_internal = library_struct_helper(structure, "to_internal");
        const char *to_public = library_struct_helper(structure, "to_public");
        const char *valid = library_struct_helper(structure, "valid");
        if (structure->enum_type) {
            fprintf(output, "static %s %s(%s value) { return value; }\n"
                            "static %s %s(%s value) { return value; }\n"
                            "static int %s(%s value) { return %s; }\n",
                    internal, to_internal, public, public, to_public, internal,
                    valid, public, emit_c_enum_valid_expression(structure, "value"));
            continue;
        }
        fprintf(output, "_Static_assert(sizeof(%s) == sizeof(%s), \"C export struct size mismatch: %s\");\n"
                        "_Static_assert(_Alignof(%s) == _Alignof(%s), \"C export struct alignment mismatch: %s\");\n",
                internal, public, structure->name.text, internal, public, structure->name.text);
        for (Binding *field = structure->fields; field; field = field->next)
            fprintf(output, "_Static_assert(offsetof(%s, %s) == offsetof(%s, %s), "
                            "\"C export struct offset mismatch: %s.%s\");\n",
                    internal, emit_c_field_name(field), public, field->name,
                    structure->name.text, field->name);
        fprintf(output, "static %s %s(%s value) {\n    %s result = {0};\n",
                internal, to_internal, public, internal);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(field->type);
            if (has_nullable_storage(field->type)) {
                emit_optional_copy(output, emit_c_format("result.%s", emit_c_field_name(field)),
                                   emit_c_format("value.%s", field->name));
                continue;
            }
            fprintf(output, "    result.%s = %s;\n", emit_c_field_name(field),
                    nested ? emit_c_format("%s(value.%s)", library_struct_helper(nested, "to_internal"),
                                           field->name) :
                             emit_c_format("value.%s", field->name));
        }
        fprintf(output, "    return result;\n}\nstatic %s %s(%s value) {\n    %s result = {0};\n",
                public, to_public, internal, public);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(field->type);
            if (has_nullable_storage(field->type)) {
                emit_optional_copy(output, emit_c_format("result.%s", field->name),
                                   emit_c_format("value.%s", emit_c_field_name(field)));
                continue;
            }
            fprintf(output, "    result.%s = %s;\n", field->name,
                    nested ? emit_c_format("%s(value.%s)", library_struct_helper(nested, "to_public"),
                                           emit_c_field_name(field)) :
                             emit_c_format("value.%s", emit_c_field_name(field)));
        }
        fprintf(output, "    return result;\n}\nstatic int %s(%s value) {\n", valid, public);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(field->type);
            if (nested)
                fprintf(output, "    if (!%s(value.%s)) return 0;\n",
                        library_struct_helper(nested, "valid"), field->name);
            else if (field->type == CHAR4)
                fprintf(output, "    if (!vo_char4_valid(value.%s)) return 0;\n",
                        field->name);
            else if (field->type == NULL_CHAR4)
                fprintf(output, "    if (value.%s.present && !vo_char4_valid(value.%s.value)) return 0;\n",
                        field->name, field->name);
        }
        fputs("    return 1;\n}\n", output);
    }
    fputc('\n', output);
}

static const char *library_prefix(void) {
    const unsigned char *name = (const unsigned char *)(vo4_context->entry_module ? vo4_context->entry_module->name : "");
    const char *encoded = "";
    size_t length = 0;
    for (const unsigned char *p = name; *p; ++p, ++length) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9'))
            encoded = emit_c_format("%s%c", encoded, *p);
        else
            encoded = emit_c_format("%s_%02x", encoded, (unsigned)*p);
    }
    return emit_c_format("vo4_p%zu_%s_", length, encoded);
}

static const char *library_ranges_overlap_name(void) {
    const char *name = "vo4_library_ranges_overlap";
    for (;;) {
        int conflict = 0;
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (function->external && equal(function->name.text, name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

static const char *native_struct_field_type(Binding *field) {
    StructType *nested = struct_for_type(field->native_field_type);
    if (nested && nested->native_struct)
        return emit_c_format("struct %s", nested->name.text);
    return field->native_field_type == BOOL ? "_Bool" : emit_c_type(field->native_field_type);
}

static void emit_native_transfer_literal_checks(FILE *output, int guard) {
    unsigned index = 0;
    for (Function *function = vo4_context->functions; function; function = function->next)
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
            int transfer_literal = parameter->native_take_policy == 8 ||
                                   parameter->native_take_policy == 9;
            int output_literal = parameter->native_owned_out_conditional &&
                                 (parameter->native_owned_out_policy == 8 ||
                                  parameter->native_owned_out_policy == 9);
            if (!function->external || (!transfer_literal && !output_literal))
                continue;
            if (!index && guard)
                fputs("#ifndef VO4_NATIVE_TRANSFER_LITERAL_CHECKS\n"
                      "#define VO4_NATIVE_TRANSFER_LITERAL_CHECKS 1\n", output);
            const char *type = emit_c_type(function->external_result);
            const char *literal = emit_c_native_transfer_literal(parameter);
            if (parameter->native_take_negative)
                fprintf(output, "typedef char vo_native_transfer_literal_out_of_range_%u"
                        "[(((%s)-1 < (%s)0) && ((intmax_t)(%s)%s == %s)) ? 1 : -1];\n",
                        ++index, type, type, type, literal, literal);
            else
                fprintf(output, "typedef char vo_native_transfer_literal_out_of_range_%u"
                        "[(((%s)%s >= (%s)0) && ((uintmax_t)(%s)%s == %s)) ? 1 : -1];\n",
                        ++index, type, literal, type, type, literal, literal);
        }
    if (index && guard)
        fputs("#endif\n", output);
}

/* Keep input-only types out of the export symbol namespace. */
static const char *input_name(Function *function, unsigned index, unsigned depth) {
    return emit_c_format("vo4_i%s%u_%u_%s", library_prefix() + strlen("vo4_p"),
                         index, depth, function->name.text);
}

static const char *input_item_type(int tag, const char *name, int header) {
    if (map_or_set_tag(tag) && map_type(tag)->value != VOID)
        return emit_c_format("%s_pair", name);
    if (library_input_child(tag))
        return emit_c_format("%s_view", name);
    return library_array_element_c_type(map_or_set_tag(tag) ? map_type(tag)->key : list_element_type(tag), header);
}

static void emit_input_check(FILE *out, Type type, const char *value) {
    if (has_nullable_storage(type)) {
        fprintf(out, "        if (%s.present) {\n", value);
        emit_input_check(out, base_value_type(type), emit_c_format("%s.value", value));
        fputs("        }\n", out);
    } else if (type == TEXT) {
        fprintf(out, "        { vo4_string_view s = %s; size_t bad;\n"
                     "          if ((!s.data && s.length) || s.length > INT64_MAX || s.length == SIZE_MAX ||\n"
                     "              s.length > UINTPTR_MAX - (uintptr_t)s.data || s.length > SIZE_MAX - *bytes ||\n"
                     "              !vo_string_valid_utf8((VoString){(const char *)s.data, s.length, 0}, &bad)) return 0;\n"
                     "          *bytes += s.length; }\n", value);
    } else if (type == CHAR4)
        fprintf(out, "        if (!vo_char4_valid(%s)) return 0;\n", value);
    else if (emit_c_managed_struct(type))
        fprintf(out, "        if (!%s(%s, bytes)) return 0;\n",
                library_struct_helper(struct_for_type(type), "check"), value);
    else if (struct_for_type(type))
        fprintf(out, "        if (!%s(%s)) return 0;\n", library_struct_helper(struct_for_type(type), "valid"), value);
}

static void emit_input_value(FILE *out, Type type, const char *slot, const char *source,
                             const char *guard) {
    int optional = has_nullable_storage(type);
    if (optional) {
        fprintf(out, "        %s.present = %s.present;\n", slot, source);
        slot = emit_c_format("%s.value", slot);
        type = base_value_type(type);
    }
    /* Keep the guard in the insertion scope even for an absent, zeroed payload. */
    if (type == TEXT)
        fprintf(out, "        VoOwner %s; vo_track_text(&%s, &%s);\n", guard, guard, slot);
    else if (emit_c_managed_struct(type))
        fprintf(out, "        VoOwner %s; vo_track_value(&%s, &%s, %s, NULL);\n",
                guard, guard, slot, emit_c_struct_helper(type, "vo_struct_drop_"));
    if (optional) {
        fprintf(out, "        if (%s.present) {\n", source);
        source = emit_c_format("%s.value", source);
    }
    if (type == TEXT)
        fprintf(out, "        vo_string_append(&%s, (VoString){(const char *)%s.data, %s.length, 0});\n",
                slot, source, source);
    else if (emit_c_managed_struct(type))
        fprintf(out, "        if (!%s(&%s, %s)) { vo_cleanup_to(owner); return 0; }\n",
                library_struct_helper(struct_for_type(type), "read"), slot, source);
    else if (struct_for_type(type))
        fprintf(out, "        %s = %s(%s);\n", slot, library_struct_helper(struct_for_type(type), "to_internal"), source);
    else
        fprintf(out, "        %s = %s;\n", slot, source);
    if (optional)
        fputs("        }\n", out);
}

static void emit_packed_value(FILE *out, Type type, const char *source, const char *target) {
    if (has_nullable_storage(type)) {
        fprintf(out, "        if (base) memset(&%s, 0, sizeof(%s));\n"
                     "        if ((%s).present) {\n"
                     "            if (base) %s.present = 1;\n", target, target, source, target);
        emit_packed_value(out, base_value_type(type), emit_c_format("(%s).value", source),
                          emit_c_format("%s.value", target));
        fputs("        }\n", out);
        return;
    }
    if (emit_c_managed_struct(type)) {
        fprintf(out, "        if (!%s(&(%s), base ? &%s : NULL, base, limit, used)) return 0;\n",
                library_struct_helper(struct_for_type(type), "pack"), source, target);
        return;
    }
    if (type == TEXT) {
        fprintf(out, "        { VoString s = %s; size_t bad;\n"
                     "          if (s.length > INT64_MAX || s.length > limit - *used ||\n"
                     "              (s.length && (!s.bytes || !vo_string_valid_utf8(s, &bad)))) return 0;\n"
                     "          if (base) {\n"
                     "              if (s.length) memcpy(base + *used, s.bytes, s.length);\n"
                     "              %s.data = s.length ? base + *used : NULL;\n"
                     "              %s.length = s.length;\n"
                     "          }\n"
                     "          *used += s.length; }\n", source, target, target);
        return;
    }
    StructType *structure = struct_for_type(type);
    if (structure)
        source = emit_c_format("%s(%s)", library_struct_helper(structure, "to_public"), source);
    if (structure || type == CHAR4)
        fprintf(out, "        if (!%s(%s)) return 0;\n",
                structure ? library_struct_helper(structure, "valid") : "vo_char4_valid", source);
    fprintf(out, "        if (base) %s = %s;\n", target, source);
}

/* Run the same walk first to measure, then to populate a single aligned block. */
static void emit_pack_level(FILE *out, int tag, const char *name, const char *item,
                            const char *next) {
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    int pair = map && map->value != VOID;
    const char *container = map ? "VoValueMap" : "VoEmbeddedList";
    fprintf(out, "static int %s_pack(VoObject *object, unsigned char *base, size_t limit,\n"
                 "        size_t *used, const %s **data, size_t *length) {\n"
                 "    %s *src = (%s *)object;\n"
                 "    if (!src || src->count > INT64_MAX) return 0;\n"
                 "    size_t n = src->count, align = _Alignof(%s);\n"
                 "    size_t pad = n ? (align - *used %% align) %% align : 0;\n"
                 "    if (pad > limit - *used) return 0;\n"
                 "    *used += pad;\n"
                 "    if (n > (limit - *used) / sizeof(%s)) return 0;\n"
                 "    %s *items = base && n ? (%s *)(base + *used) : NULL;\n"
                 "    *used += n * sizeof(*items);\n"
                 "    if (data) { *data = items; *length = n; }\n"
                 "    for (size_t i = 0; i < n; ++i) {\n",
            name, item, container, container, item, item, item, item);
    if (map) {
        const char *entry = emit_c_map_entry_type(map);
        fprintf(out, "        %s *entry = (%s *)vo_map_ordered(src)[i];\n", entry, entry);
        emit_packed_value(out, map->key, "entry->key", pair ? "items[i].key" : "items[i]");
    }
    if (next) {
        const char *slot = pair ? "items[i].value" : "items[i]";
        fprintf(out, "        if (!%s_pack(%s, base, limit, used,\n"
                     "                base ? &%s.data : NULL, base ? &%s.length : NULL)) return 0;\n",
                next, map ? "entry->header.owned" : "src->items[i]", slot, slot);
    } else if (pair)
        emit_packed_value(out, map->value, "entry->value", "items[i].value");
    else if (!map) {
        Type type = list_element_type(tag);
        emit_packed_value(out, type, emit_c_format("*(const %s *)vo_list_stored_at(src, i)",
                          emit_c_type(type)), "items[i]");
    }
    fputs("    }\n    return 1;\n}\n", out);
}

static void emit_nullable_item(FILE *out, Type type, int header) {
    if (!has_nullable_storage(type))
        return;
    const char *name = library_array_element_c_type(type, header);
    fprintf(out, "#ifndef %s_defined\n#define %s_defined\n"
                 "typedef struct %s { %s present; %s value; } %s;\n#endif\n",
            name, name, name, library_scalar_type(BOOL, header),
            library_array_element_c_type(base_value_type(type), header), name);
}

static void emit_copyback_level(FILE *out, int tag, const char *name, const char *item,
                                const char *next) {
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    int pair = map && map->value != VOID;
    const char *slot = pair ? "data[i].value" : "data[i]";
    fprintf(out, "static int %s_ranges(VoCopyPlan *plan, %s *data, size_t count) {\n"
                 "    int status = vo_copy_range(plan, data, count * sizeof(*data));\n", name, item);
    if (next)
        fprintf(out, "    for (size_t i = 0; !status && i < count; ++i)\n"
                     "        status = %s_ranges(plan, %s.data, %s.length);\n", next, slot, slot);
    const char *container = map ? "VoValueMap" : "VoEmbeddedList";
    fprintf(out, "    return status;\n}\n"
                 "static int %s_stage(VoCopyPlan *plan, VoObject *object, %s *data, size_t count) {\n"
                 "    %s *src = (%s *)object;\n"
                 "    if (!src || src->count != count) return 0;\n"
                 "    if (!count) return 1;\n", name, item, container, container);
    if (!next)
        fprintf(out, "    %s *items = vo_copy_stage(plan, data, count * sizeof(*data));\n"
                     "    if (!items) return 0;\n"
                     "    unsigned char *base = (unsigned char *)items;\n", item);
    fputs("    for (size_t i = 0; i < count; ++i) {\n", out);
    if (map) {
        const char *entry = emit_c_map_entry_type(map);
        fprintf(out, "        %s *entry = (%s *)vo_map_ordered(src)[i];\n", entry, entry);
        if (pair) {
            fprintf(out, "        %s key = {0};\n", emit_c_type(map->key));
            emit_input_value(out, map->key, "key", "data[i].key", NULL);
            fputs("        if (vo_map_at(src, &key) != &entry->header) return 0;\n", out);
        }
    }
    if (next)
        fprintf(out, "        if (!%s_stage(plan, %s, %s.data, %s.length)) return 0;\n",
                next, map ? "entry->header.owned" : "src->items[i]", slot, slot);
    else if (map)
        emit_packed_value(out, pair ? map->value : map->key, pair ? "entry->value" : "entry->key",
                          pair ? "items[i].value" : "items[i]");
    else {
        Type type = list_element_type(tag);
        emit_packed_value(out, type, emit_c_format("*(const %s *)vo_list_stored_at(src, i)",
                          emit_c_type(type)), "items[i]");
    }
    fputs("    }\n    return 1;\n}\n", out);
}

static void emit_collection_level(FILE *out, Function *function, unsigned index, unsigned depth,
                                  int tag, int header, const char *output_prefix, int both, int mutable) {
    const char *name = output_prefix ? emit_c_format("%s_%u", output_prefix, depth) :
                                      input_name(function, index, depth);
    const char *item = input_item_type(tag, name, header);
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    int pair = map && map->value != VOID;
    int child = library_input_child(tag);
    const char *next = NULL;
    const char *source = pair ? "data[i].value" : "data[i]";
    Type value = map ? map->value : child ? EMBEDDED : list_element_type(tag);
    if (map)
        emit_nullable_item(out, map->key, header);
    emit_nullable_item(out, value, header);
    if (!header) {
        for (Function *external = vo4_context->functions; external; external = external->next)
            if (external->external &&
                ((pair && equal(external->name.text, item)) ||
                 (child && equal(external->name.text, emit_c_format("%s_view", name))) ||
                 (mutable && (equal(external->name.text, emit_c_format("%s_ranges", name)) ||
                              equal(external->name.text, emit_c_format("%s_stage", name)))) ||
                 (output_prefix && equal(external->name.text, emit_c_format("%s_pack", name))) ||
                 ((!output_prefix || both) && (equal(external->name.text, emit_c_format("%s_valid", name)) ||
                                      equal(external->name.text, emit_c_format("%s_copy", name)))))) {
                locate(external->name);
                fail("external declaration conflicts with a C collection descriptor or helper");
            }
    }
    if (child) {
        next = output_prefix ? emit_c_format("%s_%u", output_prefix, depth + 1) :
                               input_name(function, index, depth + 1);
        emit_collection_level(out, function, index, depth + 1, child, header, output_prefix, both, mutable);
        fprintf(out, "typedef struct %s_view { %s%s *data; size_t length; } %s_view;\n",
                name, mutable ? "" : "const ", input_item_type(child, next, header), name);
    }
    if (pair)
        fprintf(out, "typedef struct %s { %s key; %s value; } %s;\n", item,
                library_array_element_c_type(map->key, header),
                child ? emit_c_format("%s_view", name) : library_array_element_c_type(value, header), item);
    if (header)
        return;
    if (mutable)
        emit_copyback_level(out, tag, name, item, next);
    if (output_prefix) {
        emit_pack_level(out, tag, name, item, next);
        if (!both)
            return;
    }

    fprintf(out, "static int %s_valid(const %s *data, size_t count, size_t *bytes) {\n"
                 "    if ((!data && count) || count > INT64_MAX || count > (SIZE_MAX - *bytes) / sizeof(*data) ||\n"
                 "        count > (UINTPTR_MAX - (uintptr_t)data) / sizeof(*data)) return 0;\n"
                 "    *bytes += count * sizeof(*data);\n"
                 "    for (size_t i = 0; i < count; ++i) {\n", name, item);
    if (map)
        emit_input_check(out, map->key, pair ? "data[i].key" : "data[i]");
    if (child)
        fprintf(out, "        if (!%s_valid(%s.data, %s.length, bytes)) return 0;\n", next, source, source);
    else if (value != VOID)
        emit_input_check(out, value, source);
    fputs("    }\n    return 1;\n}\n", out);

    fprintf(out, "static int %s_copy(VoOwner *owner, const %s *data, size_t count) {\n", name, item);
    if (map)
        fprintf(out, "    VoValueMap *dst = vo_map_new_owner(owner, &vo_map_type_%d);\n", -tag);
    else if (child)
        fprintf(out, "    VoEmbeddedList *dst = vo_list_new_owner(owner, &%s_type);\n",
                emit_c_child_symbol(NULL, tag));
    else
        fprintf(out, "    VoEmbeddedList *dst = vo_list_new_stored(owner, %s);\n",
                emit_c_lowering_list_storage_arguments(tag));
    fputs("    for (size_t i = 0; i < count; ++i) {\n", out);
    if (map) {
        fprintf(out, "        %s entry = {0};\n", emit_c_map_entry_type(map));
        emit_input_value(out, map->key, "entry.key", pair ? "data[i].key" : "data[i]", "key_guard");
        fputs("        if (vo_map_at(dst, &entry.key)) { vo_cleanup_to(owner); return 0; }\n", out);
    }
    if (child) {
        fprintf(out, "        VoOwner nested;\n"
                     "        if (!%s_copy(&nested, %s.data, %s.length)) { vo_cleanup_to(owner); return 0; }\n",
                next, source, source);
        if (map)
            fputs("        vo_map_require(vo_map_put_embedded(dst, &entry.key, &entry.header, &nested, 0));\n", out);
        else
            fputs("        vo_require_list(vo_list_append_prepared(dst, NULL, nested.object));\n"
                  "        vo_disarm_owner(&nested);\n", out);
    } else if (map) {
        if (pair)
            emit_input_value(out, value, "entry.value", source, "value_guard");
        fputs("        vo_map_require(vo_map_put(dst, &entry.key, &entry.header, 1));\n", out);
        if (emit_c_managed_value(value))
            fputs("        vo_disarm_owner(&value_guard);\n", out);
    } else {
        fprintf(out, "        %s element = {0};\n", emit_c_type(value));
        emit_input_value(out, value, "element", source, "value_guard");
        fputs("        vo_require_list(vo_list_add_stored(dst, &element));\n", out);
        if (emit_c_managed_value(value))
            fputs("        vo_disarm_owner(&value_guard);\n", out);
    }
    if (map && emit_c_managed_value(map->key))
        fputs("        vo_disarm_owner(&key_guard);\n", out);
    fputs("    }\n    return 1;\n}\n", out);
}

static const char *output_prefix_for(Binding *parameter) {
    return emit_c_format("vo4_o%s%s", library_prefix() + strlen("vo4_p"),
                         collection_shape(parameter->list_type));
}

static void emit_collection_output(FILE *out, Binding *parameter, int header) {
    const char *prefix = output_prefix_for(parameter);
    const char *name = library_array_type_name_for(parameter, header);
    emit_collection_level(out, NULL, 0, 0, parameter->list_type, header, prefix, 0, 0);
    fprintf(out, "typedef struct %s { const %s *data; size_t length, element_size; uint64_t _token; } %s;\n",
            name, input_item_type(parameter->list_type, emit_c_format("%s_0", prefix), header), name);
}

static void emit_collection_inputs(FILE *out, int header) {
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        unsigned index = 0;
        for (Binding *p = function->parameters; p; p = p->next, ++index)
            if (library_collection_input(p))
                emit_collection_level(out, function, index, 0, p->list_type, header, NULL, 0,
                                      library_array_copyback(p));
    }
}

static const char *managed_field_prefix(StructType *s, Binding *field) {
    return emit_c_format("%s_%s", library_struct_type(s), emit_c_name("f", field->name));
}

static const char *managed_result_type(StructType *s) {
    return emit_c_format("%s_owned", library_struct_type(s));
}

static const char *managed_release_name(StructType *s) {
    return emit_c_format("%sstruct_release_%s", library_prefix(), library_struct_type(s));
}

static int managed_result_exported(StructType *s) {
    for (Function *f = vo4_context->functions; f; f = f->next)
        if (library_export(f) && f->type == s->type)
            return 1;
    return 0;
}

static void emit_managed_conversions(FILE *out, StructType *s, const char *view) {
    const char *internal = emit_c_type(s->type);
    fprintf(out, "static int %s(%s value, size_t *bytes) {\n",
            library_struct_helper(s, "check"), view);
    for (Binding *f = s->fields; f; f = f->next) {
        const char *src = emit_c_format("value.%s", f->name);
        if (f->type == EMBEDDED)
            fprintf(out, "    if ((!%s.present && (%s.data || %s.length)) ||\n"
                         "        !%s_0_valid(%s.data, %s.length, bytes)) return 0;\n",
                    src, src, src, managed_field_prefix(s, f), src, src);
        else
            emit_input_check(out, f->type, src);
    }
    fprintf(out, "    return 1;\n}\nstatic int %s(%s value) {\n"
                 "    size_t bytes = 0; return %s(value, &bytes);\n}\n",
            library_struct_helper(s, "valid"), view, library_struct_helper(s, "check"));

    /* The caller tracks the zero-initialized destination for the entire conversion. */
    fprintf(out, "static int %s(%s *dst, %s value) {\n",
            library_struct_helper(s, "read"), internal, view);
    for (Binding *f = s->fields; f; f = f->next) {
        const char *src = emit_c_format("value.%s", f->name);
        const char *dst = emit_c_format("dst->%s", emit_c_field_name(f));
        if (f->type == EMBEDDED)
            fprintf(out, "    if (%s.present) {\n"
                         "        VoOwner child;\n"
                         "        if (!%s_0_copy(&child, %s.data, %s.length)) { vo_release_owner(); return 0; }\n"
                         "        %s = child.object; vo_disarm_owner(&child);\n"
                         "    }\n", src, managed_field_prefix(s, f), src, src, dst);
        else if (f->type == TEXT)
            fprintf(out, "    vo_string_append(&%s, (VoString){(const char *)%s.data, %s.length, 0});\n",
                    dst, src, src);
        else if (emit_c_managed_struct(f->type))
            fprintf(out, "    if (!%s(&%s, %s)) return 0;\n",
                    library_struct_helper(struct_for_type(f->type), "read"), dst, src);
        else
            emit_input_value(out, f->type, dst, src, NULL);
    }
    fputs("    return 1;\n}\n", out);

    fprintf(out, "static int %s(const %s *src, %s *dst, unsigned char *base, size_t limit, size_t *used) {\n"
                 "    if (base) *dst = (%s){0};\n",
            library_struct_helper(s, "pack"), internal, view, view);
    for (Binding *f = s->fields; f; f = f->next) {
        const char *src = emit_c_format("src->%s", emit_c_field_name(f));
        const char *dst = emit_c_format("dst->%s", f->name);
        if (f->type == EMBEDDED)
            fprintf(out, "    if (%s) {\n"
                         "        if (base) %s.present = 1;\n"
                         "        if (!%s_0_pack(%s, base, limit, used, base ? &%s.data : NULL,\n"
                         "                       base ? &%s.length : NULL)) return 0;\n"
                         "    }\n", src, dst, managed_field_prefix(s, f), src, dst, dst);
        else
            emit_packed_value(out, f->type, src, dst);
    }
    fputs("    return 1;\n}\n", out);
}

static void emit_managed_views(FILE *out, int header) {
    int max_depth = 0;
    for (StructType *s = vo4_context->struct_layouts; s; s = s->layout_next)
        if (s->managed && s->library_depth > max_depth)
            max_depth = s->library_depth;
    for (int depth = 1; depth <= max_depth; ++depth)
    for (StructType *s = vo4_context->struct_layouts; s; s = s->layout_next) {
        if (!s->managed || s->library_depth != depth || !library_struct_is_public(s))
            continue;
        const char *view = header ? library_struct_type(s) : library_image_struct_type(s);
        for (Binding *f = s->fields; f; f = f->next)
            if (f->type == EMBEDDED) {
                const char *prefix = managed_field_prefix(s, f);
                emit_collection_level(out, NULL, 0, 0, f->list_type, header, prefix, 1, 0);
                fprintf(out, "typedef struct %s_field { const %s *data; size_t length; %s present; } %s_field;\n",
                        prefix, input_item_type(f->list_type, emit_c_format("%s_0", prefix), header),
                        library_scalar_type(BOOL, header), prefix);
            }
        fprintf(out, "typedef struct %s {\n", view);
        for (Binding *f = s->fields; f; f = f->next)
            fprintf(out, "    %s %s;\n", f->type == EMBEDDED ?
                    emit_c_format("%s_field", managed_field_prefix(s, f)) :
                    library_struct_field_type(f, header), f->name);
        fprintf(out, "} %s;\n", view);
        const char *legacy = library_legacy_struct_type(s);
        if (legacy)
            fprintf(out, "typedef %s %s;\n", view, legacy);
        if (!header)
            emit_managed_conversions(out, s, view);
        if (!managed_result_exported(s))
            continue;
        const char *owned = managed_result_type(s);
        const char *release = managed_release_name(s);
        for (Function *f = vo4_context->functions; f; f = f->next)
            if ((library_export(f) && equal(emit_c_format("%s%s", library_prefix(), f->name.text), release)) ||
                (f->external && (equal(f->name.text, release) || equal(f->name.text, owned)))) {
                locate(f->name);
                fail("function declaration conflicts with a managed struct result or release");
            }
        fprintf(out, "typedef struct %s { const %s *data; uint64_t _token; } %s;\n", owned, view, owned);
        if (header)
            fprintf(out, "vo4_status %s(vo4_context *context, %s *result);\n", release, owned);
    }
}

static void emit_copyback_preflight(FILE *out, Function *function) {
    fputs("    VoCopyPlan *plan = &call_state->plan;\n", out);
    if (function->type != VOID)
        fputs("    status = vo_copy_range(plan, result, sizeof(*result));\n", out);
    unsigned index = 0;
    for (Binding *p = function->parameters; p; p = p->next, ++index) {
        if (library_collection_copyback(p))
            fprintf(out, "    if (!status) status = %s_ranges(plan, argument_%u, argument_%u_length);\n",
                    input_name(function, index, 0), index, index);
        else if (library_array_copyback(p))
            fprintf(out, "    if (!status) status = vo_copy_range(plan, argument_%u, argument_%u_length * sizeof(*argument_%u));\n",
                    index, index, index);
        else if (library_array_output(p) || library_buffer_parameter(p))
            fprintf(out, "    if (!status) status = vo_copy_range(plan, argument_%u_result, sizeof(*argument_%u_result));\n",
                    index, index);
        else if (p->library_struct_pointer == 2)
            fprintf(out, "    if (!status) status = vo_copy_range(plan, argument_%u, sizeof(*argument_%u));\n",
                    index, index);
    }
    fputs("    if (!status) status = vo_copy_validate(plan);\n"
          "    if (status) goto input_rejected;\n", out);
}

static void emit_library_exports(FILE *output, FILE *header) {
    const char *prefix = library_prefix();
    if (header) {
        for (Function *function = vo4_context->functions; function; function = function->next) {
            if (!function->external && emit_c_is_entry(function)) {
                locate(function->name);
                fail("standalone C libraries cannot define main");
            }
            if (function->external &&
                (equal(function->name.text, emit_c_format("%scontext_create", prefix)) ||
                 equal(function->name.text, emit_c_format("%scontext_destroy", prefix)) ||
                 equal(function->name.text, emit_c_format("%slast_error", prefix)) ||
                 equal(function->name.text, emit_c_format("%slast_error_message", prefix)) ||
                 equal(function->name.text, emit_c_format("%sabi_version", prefix)) ||
                 equal(function->name.text, emit_c_format("%sbuffer_release", prefix)))) {
                locate(function->name);
                fail("external declaration conflicts with a C library lifecycle export");
            }
            if (!library_export(function))
                continue;
            const char *name = emit_c_format("%s%s", prefix, function->name.text);
            for (Function *owner = vo4_context->functions; owner; owner = owner->next)
                if (library_export(owner)) {
                    for (Binding *parameter = owner->parameters; parameter; parameter = parameter->next) {
                        if (library_nested_array(parameter)) {
                            const char *row_type = library_nested_row_type_name(1);
                            if (equal(name, row_type)) {
                                locate(function->name);
                                fail("C export '%s' conflicts with a nested array row descriptor", name);
                            }
                            for (Function *external = vo4_context->functions; external; external = external->next)
                                if (external->external && equal(external->name.text, row_type)) {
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
                            for (Function *external = vo4_context->functions; external; external = external->next)
                                if (external->external && equal(external->name.text, array_type)) {
                                    locate(function->name);
                                    fail("external declaration conflicts with a typed array descriptor");
                                }
                            const char *release = library_array_release_name_for(parameter, 1);
                            if (equal(name, release)) {
                                locate(function->name);
                                fail("C export '%s' conflicts with a typed array release export", name);
                            }
                            for (Function *external = vo4_context->functions; external; external = external->next)
                                if (external->external && equal(external->name.text, release)) {
                                    locate(function->name);
                                    fail("external declaration conflicts with a typed array release export");
                                }
                        }
                    }
                }
            for (Function *other = vo4_context->functions; other != function; other = other->next)
                if (library_export(other) && equal(function->name.text, other->name.text)) {
                    locate(function->name);
                    fail("duplicate C export '%s'", name);
                }
            for (Function *other = vo4_context->functions; other; other = other->next)
                if (other->external && equal(name, other->name.text)) {
                    locate(function->name);
                    fail("C export '%s' conflicts with an external declaration", name);
                }
        }
        fputs("#include <stdint.h>\n#include <stddef.h>\n"
              "#if defined(VO4_ABI_VERSION_MAJOR) && VO4_ABI_VERSION_MAJOR != 2\n"
              "#error Incompatible Vo4 C ABI headers\n"
              "#endif\n"
              "#ifndef VO4_ABI_VERSION_MAJOR\n"
              "#define VO4_ABI_VERSION_MAJOR 2\n"
              "#endif\n"
              "#ifndef VO4_C_ABI_COMPAT_DEFINED\n"
              "#define VO4_C_ABI_COMPAT_DEFINED\n"
              "static inline int vo4_abi_compatible(uint32_t actual, uint32_t required) {\n"
              "    return (actual >> 16) == (required >> 16) && (actual & 0xffffu) >= (required & 0xffffu);\n"
              "}\n"
              "#endif\n"
              "#ifndef VO4_C_ABI_TYPES_DEFINED\n"
              "#define VO4_C_ABI_TYPES_DEFINED\n"
              "typedef struct VoLibraryContext vo4_context;\n"
              "typedef int32_t vo4_status;\n"
              "#ifdef __cplusplus\n"
              "typedef bool vo4_bool;\n"
              "#else\n"
              "typedef _Bool vo4_bool;\n"
              "#endif\n"
              "typedef struct { unsigned char *data; size_t length; } vo4_buffer;\n"
              "typedef struct { const char *name, *path; int32_t line; } vo4_error;\n"
              "enum { VO4_OK, VO4_INVALID_ARGUMENT, VO4_BUSY, VO4_REENTRANT,\n"
              "       VO4_FAILED, VO4_PLATFORM_ERROR, VO4_EXCEPTION, VO4_FATAL, VO4_BUFFER_TOO_SMALL };\n"
              "#endif\n"
              "#ifdef __cplusplus\nextern \"C\" {\n#endif\n", header);
        if (library_has_string_array())
            fputs("#ifndef VO4_C_STRING_VIEW_DEFINED\n#define VO4_C_STRING_VIEW_DEFINED\n"
                  "typedef struct { const unsigned char *data; size_t length; } vo4_string_view;\n"
                  "#endif\n", header);
        fprintf(header, "#define %sABI_VERSION UINT32_C(0x%08x)\n"
                        "uint32_t %sabi_version(void);\n"
                        "vo4_status %scontext_create(vo4_context **result);\n"
                        "vo4_status %scontext_destroy(vo4_context *context);\n"
                        "vo4_status %slast_error(vo4_context *context, vo4_error *result);\n"
                        "vo4_status %slast_error_message(vo4_context *context, char *buffer, size_t capacity, size_t *required);\n"
                        "vo4_status %sbuffer_release(vo4_buffer *buffer);\n",
                        prefix, library_abi_version(),
                        prefix, prefix, prefix, prefix, prefix, prefix);
        emit_library_struct_declarations(header, 1);
        emit_managed_views(header, 1);
        emit_library_array_types(header, 1);
        emit_collection_inputs(header, 1);
        for (Function *function = vo4_context->functions; function; function = function->next)
            if (library_export(function))
                for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                    if (library_array_output(parameter) &&
                        library_first_array_output(function, parameter))
                        fprintf(header, "vo4_status %s(vo4_context *context, %s *array);\n",
                                library_array_release_name_for(parameter, 1),
                                library_array_type_name_for(parameter, 1));
        for (Function *function = vo4_context->functions; function; function = function->next) {
            if (!library_export(function))
                continue;
            fprintf(header, "vo4_status %s%s(vo4_context *context", prefix, function->name.text);
            unsigned index = 0;
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
                if (library_array_output(parameter))
                    fprintf(header, ", %s *argument_%u_result",
                            library_array_type_name_for(parameter, 1), index);
                else if (library_array_parameter(parameter)) {
                    if (library_collection_input(parameter))
                        fprintf(header, ", %s%s *argument_%u, size_t argument_%u_length",
                                library_array_copyback(parameter) ? "" : "const ",
                                input_item_type(parameter->list_type, input_name(function, index, 0), 1), index, index);
                    else if (library_nested_array(parameter))
                        fprintf(header, ", const %s *argument_%u, size_t argument_%u_length",
                                library_nested_row_type_name(1), index, index);
                    else
                        fprintf(header, ", %s%s *argument_%u, size_t argument_%u_length",
                                library_array_copyback(parameter) ? "" : "const ",
                                library_array_element_c_type(library_array_element(parameter), 1),
                                index, index);
                }
                else if (library_buffer_parameter(parameter))
                    fprintf(header, ", const unsigned char *argument_%u, size_t argument_%u_length, vo4_buffer *argument_%u_result",
                            index, index, index);
                else if (parameter->type == TEXT)
                    fprintf(header, ", const unsigned char *argument_%u, size_t argument_%u_length", index, index);
                else {
                    StructType *structure = struct_for_type(parameter->type);
                    fprintf(header, ", %s%s%s argument_%u",
                            parameter->library_struct_pointer == 1 ? "const " : "",
                            structure ? library_struct_type(structure) :
                                        library_scalar_type(parameter->type, 1),
                            parameter->library_struct_pointer ? " *" : "", index);
                }
            if (function->type != VOID)
            {
                StructType *structure = struct_for_type(function->type);
                fprintf(header, ", %s *result", function->type == TEXT ? "vo4_buffer" :
                        structure && structure->managed ? managed_result_type(structure) :
                        structure ? library_struct_type(structure) : library_scalar_type(function->type, 1));
            }
            fputs(");\n", header);
        }
        fputs("#ifdef __cplusplus\n}\n#endif\n", header);
        if (fflush(header) || ferror(header))
            fail("could not write C library header");
    }
    fputs("#ifdef VO4_LIBRARY_RUNTIME\n"
          "#ifdef _WIN32\n"
          "#define VO4_LIBRARY_EXPORT __declspec(dllexport)\n"
          "#else\n"
          "#define VO4_LIBRARY_EXPORT __attribute__((visibility(\"default\")))\n"
          "#endif\n", output);
    fprintf(output, "VO4_LIBRARY_EXPORT uint32_t %sabi_version(void) {\n"
          "    return UINT32_C(0x%08x);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %scontext_create(VoLibraryContext **result) {\n"
          "    return vo_library_context_create(result);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %scontext_destroy(VoLibraryContext *context) {\n"
          "    return vo_library_context_destroy(context);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %slast_error(VoLibraryContext *context, VoLibraryError *result) {\n"
          "    return vo_library_last_error(context, result);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %slast_error_message(VoLibraryContext *context, char *buffer, size_t capacity, size_t *required) {\n"
          "    return vo_library_last_error_message(context, buffer, capacity, required);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %sbuffer_release(VoLibraryBuffer *buffer) {\n"
          "    return vo_library_buffer_release(buffer);\n"
          "}\n",           prefix, library_abi_version(),
          prefix, prefix, prefix, prefix, prefix);
    emit_library_struct_declarations(output, 0);
    if (library_has_string_array())
        fputs("typedef struct { const unsigned char *data; size_t length; } vo4_string_view;\n"
              "static int vo_library_string_array_copy(VoEmbeddedList *list, void **result) {\n"
              "    size_t count = list->count, total, bad;\n"
              "    if (count > SIZE_MAX / sizeof(vo4_string_view)) return VO4_LIBRARY_FAILED;\n"
              "    total = count * sizeof(vo4_string_view);\n"
              "    for (size_t i = 0; i < count; ++i) {\n"
              "        VoString s = *(VoString *)vo_list_stored_at(list, i);\n"
              "        if (!vo_string_valid_utf8(s, &bad) || s.length > SIZE_MAX - total)\n"
              "            return VO4_LIBRARY_FAILED;\n"
              "        total += s.length;\n"
              "    }\n"
              "    if (!total) { *result = NULL; return VO4_LIBRARY_OK; }\n"
              "    vo4_string_view *copy = malloc(total);\n"
              "    if (!copy) return VO4_LIBRARY_FAILED;\n"
              "    unsigned char *bytes = (unsigned char *)(copy + count);\n"
              "    for (size_t i = 0; i < count; ++i) {\n"
              "        VoString s = *(VoString *)vo_list_stored_at(list, i);\n"
              "        copy[i] = (vo4_string_view){s.length ? bytes : NULL, s.length};\n"
              "        if (s.length) { memcpy(bytes, s.bytes, s.length); bytes += s.length; }\n"
              "    }\n"
              "    *result = copy; return VO4_LIBRARY_OK;\n"
              "}\n", output);
    emit_managed_views(output, 0);
    emit_library_array_types(output, 0);
    emit_collection_inputs(output, 0);
    if (library_has_nested_array())
        fprintf(output,
                "static int %s(VoEmbeddedList *list, void **result) {\n"
                "    if (!list || !result) return VO4_LIBRARY_FAILED;\n"
                "    size_t rows_count = list->count, value_count = 0, total_bytes;\n"
                "    if (rows_count > INT64_MAX || rows_count > SIZE_MAX / sizeof(%s)) return VO4_LIBRARY_FAILED;\n"
                "    size_t rows_bytes = rows_count * sizeof(%s);\n"
                "    for (size_t i = 0; i < rows_count; ++i) {\n"
                "        VoEmbeddedList *row = (VoEmbeddedList *)list->items[i];\n"
                "        int64_t count = row ? vo_list_count(row) : -1;\n"
                "        if (count < 0 || (uint64_t)count > SIZE_MAX / sizeof(int32_t) ||\n"
                "            (uint64_t)count > SIZE_MAX - value_count ||\n"
                "            value_count + (size_t)count > SIZE_MAX / sizeof(int32_t) ||\n"
                "            value_count + (size_t)count > INT64_MAX)\n"
                "            return VO4_LIBRARY_FAILED;\n"
                "        value_count += (size_t)count;\n"
                "    }\n"
                "    size_t values_bytes = value_count * sizeof(int32_t);\n"
                "    if (rows_bytes > SIZE_MAX - values_bytes) return VO4_LIBRARY_FAILED;\n"
                "    total_bytes = rows_bytes + values_bytes;\n"
                "    if (!total_bytes) { *result = NULL; return VO4_LIBRARY_OK; }\n"
                "    %s *rows = malloc(total_bytes);\n"
                "    if (!rows) return VO4_LIBRARY_FAILED;\n"
                "    int32_t *values = value_count ? (int32_t *)(rows + rows_count) : NULL;\n"
                "    size_t offset = 0;\n"
                "    for (size_t i = 0; i < rows_count; ++i) {\n"
                "        VoEmbeddedList *row = (VoEmbeddedList *)list->items[i];\n"
                "        size_t count = row->count;\n"
                "        rows[i].data = count ? values + offset : NULL;\n"
                "        rows[i].length = count;\n"
                "        for (size_t j = 0; j < count; ++j)\n"
                "            values[offset++] = *(const int32_t *)vo_list_stored_at(row, j);\n"
                "    }\n"
                "    *result = rows;\n"
                "    return VO4_LIBRARY_OK;\n"
                "}\n",
                library_nested_array_helper_name(), library_nested_row_type_name(0),
                library_nested_row_type_name(0), library_nested_row_type_name(0));
    fputs("static int vo_library_array_release_item(VoLibraryContext *context, void *data,\n"
          "        size_t length, size_t element_size, uint64_t token, int element_type) {\n"
          "    if (!context || context->identity != &vo_library_identity || !token)\n"
          "        return VO4_LIBRARY_INVALID_ARGUMENT;\n"
          "    if (!vo_runtime_thread_ready()) return VO4_LIBRARY_PLATFORM_ERROR;\n"
          "    if (vo_active_runtime != &vo_default_runtime) return VO4_LIBRARY_REENTRANT;\n"
          "    int status = vo_library_lock(context);\n"
          "    if (status != VO4_LIBRARY_OK) return status;\n"
          "    VoLibraryArray **link = &context->arrays;\n"
          "    while (*link && (*link)->token != token) link = &(*link)->next;\n"
          "    if (!*link || (*link)->data != data || (*link)->length != length ||\n"
          "        (*link)->element_size != element_size || (*link)->element_type != element_type) {\n"
          "        vo_library_unlock(context);\n"
          "        return VO4_LIBRARY_INVALID_ARGUMENT;\n"
          "    }\n"
          "    VoLibraryArray *owned = *link;\n"
          "    *link = owned->next;\n"
          "    free(owned->data);\n"
          "    free(owned);\n"
          "    vo_library_unlock(context);\n"
          "    return VO4_LIBRARY_OK;\n"
          "}\n", output);
    for (StructType *s = vo4_context->struct_layouts; s; s = s->layout_next)
        if (s->managed && managed_result_exported(s))
            fprintf(output,
                    "VO4_LIBRARY_EXPORT int32_t %s(VoLibraryContext *context, %s *result) {\n"
                    "    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                    "    int status = vo_library_array_release_item(context, (void *)result->data,\n"
                    "        1, sizeof(*result->data), result->_token, %d);\n"
                    "    if (status == VO4_LIBRARY_OK) *result = (%s){0};\n"
                    "    return status;\n}\n",
                    managed_release_name(s), managed_result_type(s), 0x10000000 + s->type, managed_result_type(s));
    for (Function *function = vo4_context->functions; function; function = function->next)
        if (library_export(function))
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_array_output(parameter) &&
                    library_first_array_output(function, parameter)) {
                    fprintf(output,
                            "VO4_LIBRARY_EXPORT int32_t %s(VoLibraryContext *context, %s *array) {\n"
                            "    if (!array) return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                            "    int status = vo_library_array_release_item(context, (void *)array->data,\n"
                            "        array->length, array->element_size, array->_token, %d);\n"
                            "    if (status == VO4_LIBRARY_OK) *array = (%s){0};\n"
                            "    return status;\n"
                            "}\n",
                            library_array_release_name_for(parameter, 0),
                            library_array_type_name_for(parameter, 0),
                            library_array_registry_type(parameter),
                            library_array_type_name_for(parameter, 0));
                }
    fprintf(output, "static int %s(const void *left, size_t left_length,\n"
                    "                                    const void *right, size_t right_length) {\n"
                    "    uintptr_t a = (uintptr_t)left, b = (uintptr_t)right;\n"
                    "    if (!left_length || !right_length) return 0;\n"
                    "    if (left_length > UINTPTR_MAX - a || right_length > UINTPTR_MAX - b) return 1;\n"
                    "    return a < b + right_length && b < a + left_length;\n"
                    "}\n", library_ranges_overlap_name());
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        StructType *managed = emit_c_managed_struct(function->type) ? struct_for_type(function->type) : NULL;
        fprintf(output, "VO4_LIBRARY_EXPORT int32_t %s%s(VoLibraryContext *context",
                prefix, function->name.text);
        unsigned index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_array_output(parameter))
                fprintf(output, ", %s *argument_%u_result",
                        library_array_type_name_for(parameter, 0), index);
            else if (library_array_parameter(parameter)) {
                if (library_collection_input(parameter))
                    fprintf(output, ", %s%s *argument_%u, size_t argument_%u_length",
                            library_array_copyback(parameter) ? "" : "const ",
                            input_item_type(parameter->list_type, input_name(function, index, 0), 0), index, index);
                else if (library_nested_array(parameter))
                    fprintf(output, ", const %s *argument_%u, size_t argument_%u_length",
                            library_nested_row_type_name(0), index, index);
                else
                    fprintf(output, ", %s%s *argument_%u, size_t argument_%u_length",
                            library_array_copyback(parameter) ? "" : "const ",
                            library_array_element_c_type(library_array_element(parameter), 0),
                            index, index);
            }
            else if (library_buffer_parameter(parameter))
                fprintf(output, ", const unsigned char *argument_%u, size_t argument_%u_length, VoLibraryBuffer *argument_%u_result",
                        index, index, index);
            else if (parameter->type == TEXT)
                fprintf(output, ", const unsigned char *argument_%u, size_t argument_%u_length", index, index);
            else {
                StructType *structure = struct_for_type(parameter->type);
                fprintf(output, ", %s%s%s argument_%u",
                        parameter->library_struct_pointer == 1 ? "const " : "",
                        structure ? library_image_struct_type(structure) :
                                    library_scalar_type(parameter->type, 0),
                        parameter->library_struct_pointer ? " *" : "", index);
            }
        if (function->type != VOID)
        {
            StructType *structure = struct_for_type(function->type);
            fprintf(output, ", %s *result", function->type == TEXT ? "VoLibraryBuffer" :
                    managed ? managed_result_type(managed) :
                    structure ? library_image_struct_type(structure) : library_scalar_type(function->type, 0));
        }
        fputs(") {\n", output);
        if (function->type != VOID)
            fputs("    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;\n", output);
        if (managed)
            fputs("    if (result->data || result->_token) return VO4_LIBRARY_INVALID_ARGUMENT;\n", output);
        const char *state_type = emit_c_format("VoLibraryState_%s",
                                               emit_c_function_name(function));
        fprintf(output, "    typedef struct %s {\n", state_type);
        int state_fields = 0;
        int copy_plan = library_has_copyback_plan(function);
        if (copy_plan)
            fputs("        VoCopyPlan plan;\n", output);
        if (managed) {
            fputs("        VoLibraryArray *managed_result;\n", output);
            state_fields++;
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (library_buffer_parameter(parameter) || parameter->type == TEXT) {
                fprintf(output, "        VoOwner owner_%u;\n", index);
                state_fields++;
            }
            if (parameter->type == TEXT) {
                fprintf(output, "        VoString text_%u;\n", index);
                state_fields++;
            }
            if (library_buffer_parameter(parameter)) {
                fprintf(output, "        VoNativeBuffer *buffer_%u;\n", index);
                state_fields++;
            }
            if (library_array_parameter(parameter)) {
                fprintf(output, "        VoOwner array_owner_%u, weak_owner_%u;\n"
                                "        VoEmbeddedList *array_list_%u;\n"
                                "        VoWeakControl *volatile array_handle_%u;\n"
                                "        void *array_copy_%u;\n",
                        index, index, index, index, index);
                state_fields += 5;
                if (library_array_output(parameter)) {
                    fprintf(output, "        VoLibraryArray *array_result_entry_%u;\n"
                                    "        void *array_result_data_%u;\n",
                            index, index);
                    state_fields += 2;
                }
            }
        }
        if (function->type == TEXT) {
            fputs("        VoLibraryBuffer staged_text_result;\n", output);
            state_fields++;
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter)) {
                fprintf(output, "        VoLibraryBuffer staged_buffer_%u;\n", index);
                state_fields++;
            }
        if (!state_fields)
            fputs("        unsigned char unused;\n", output);
        fprintf(output, "    } %s;\n", state_type);
        fprintf(output, "    %s *call_state;\n", state_type);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (parameter->library_struct_pointer != 2)
                continue;
            const char *slot = emit_c_format("argument_%u", index);
            if (function->type != VOID)
                library_output_overlap_check(output, slot, "result");
            unsigned other_index = 0;
            for (Binding *other = function->parameters; other; other = other->next, ++other_index) {
                if (library_buffer_parameter(other))
                    library_output_overlap_check(output, slot,
                            emit_c_format("argument_%u_result", other_index));
                else if (other_index < index && other->library_struct_pointer == 2)
                    library_output_overlap_check(output, slot,
                            emit_c_format("argument_%u", other_index));
                else if (library_array_output(other))
                    library_output_overlap_check(output, slot,
                            emit_c_format("argument_%u_result", other_index));
            }
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_array_output(parameter)) {
                fprintf(output, "    if (!argument_%u_result) return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index);
                if (function->type != VOID)
                    library_output_overlap_check(output,
                            emit_c_format("argument_%u_result", index), "result");
                unsigned other_index = 0;
                for (Binding *other = function->parameters; other; other = other->next, ++other_index) {
                    if (other == parameter)
                        continue;
                    if (other->library_struct_pointer == 2)
                        library_output_overlap_check(output,
                                emit_c_format("argument_%u_result", index),
                                emit_c_format("argument_%u", other_index));
                    else if (library_array_output(other) && other_index < index)
                        library_output_overlap_check(output,
                                emit_c_format("argument_%u_result", index),
                                emit_c_format("argument_%u_result", other_index));
                    else if (library_buffer_parameter(other))
                        library_output_overlap_check(output,
                                emit_c_format("argument_%u_result", index),
                                emit_c_format("argument_%u_result", other_index));
                    else if (!copy_plan && library_array_copyback(other))
                        fprintf(output, "    if (%s(argument_%u_result, sizeof(*argument_%u_result),\n"
                                        "                               argument_%u, argument_%u_length * sizeof(*argument_%u)))\n"
                                        "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                                library_ranges_overlap_name(), index, index,
                                other_index, other_index, other_index);
                }
            } else if (library_collection_input(parameter)) {
                fprintf(output, "    { size_t bytes = 0;\n"
                                "      if (!%s_valid(argument_%u, argument_%u_length, &bytes)) return VO4_LIBRARY_INVALID_ARGUMENT; }\n",
                        input_name(function, index, 0), index, index);
            } else if (library_array_parameter(parameter)) {
                Type element = library_array_element(parameter);
                fprintf(output, "    if ((!argument_%u && argument_%u_length) ||\n"
                                "        argument_%u_length > INT64_MAX ||\n"
                                "        argument_%u_length > SIZE_MAX / sizeof(*argument_%u) ||\n"
                                "        argument_%u_length > (UINTPTR_MAX - (uintptr_t)argument_%u) / sizeof(*argument_%u))\n"
                                "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index, index, index, index, index);
                if (library_nested_array(parameter))
                    fprintf(output,
                            "    size_t nested_sum_%u = 0;\n"
                            "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u) {\n"
                            "        size_t row_length = argument_%u[check_%u].length;\n"
                            "        if ((!argument_%u[check_%u].data && row_length) ||\n"
                            "            row_length > INT64_MAX || row_length > SIZE_MAX / sizeof(int32_t) ||\n"
                            "            (row_length && row_length >\n"
                            "                (UINTPTR_MAX - (uintptr_t)argument_%u[check_%u].data) / sizeof(int32_t)) ||\n"
                            "            row_length > SIZE_MAX - nested_sum_%u ||\n"
                            "            nested_sum_%u + row_length > INT64_MAX ||\n"
                            "            nested_sum_%u + row_length > SIZE_MAX / sizeof(int32_t))\n"
                            "            return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                            "        nested_sum_%u += row_length;\n"
                            "    }\n",
                            index,
                            index, index, index, index, index,
                            index, index, index, index,
                            index, index, index, index, index);
                else if (element == CHAR4)
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u)\n"
                                    "        if (!vo_char4_valid(argument_%u[check_%u]))\n"
                                    "            return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index, index, index);
                else if (element == TEXT)
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u) {\n"
                                    "        vo4_string_view s = argument_%u[check_%u]; size_t bad;\n"
                                    "        if ((!s.data && s.length) || s.length == SIZE_MAX ||\n"
                                    "            s.length > UINTPTR_MAX - (uintptr_t)s.data ||\n"
                                    "            (uint64_t)s.length > INT64_MAX ||\n"
                                    "            !vo_string_valid_utf8((VoString){(const char *)s.data, s.length, 0}, &bad))\n"
                                    "            return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                                    "    }\n",
                            index, index, index, index, index, index);
                else if (struct_for_type(element))
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u)\n"
                                    "        if (!%s(argument_%u[check_%u]))\n"
                                    "            return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index,
                            library_struct_helper(struct_for_type(element), "valid"),
                            index, index);
            } else if (library_buffer_parameter(parameter)) {
                fprintf(output, "    if (!argument_%u_result || (!argument_%u && argument_%u_length) ||\n"
                                "        argument_%u_length > INT64_MAX) return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index);
                if (function->type != VOID)
                    fprintf(output, "    if ((uintptr_t)argument_%u_result <= (uintptr_t)result ?\n"
                                    "        (uintptr_t)result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result) :\n"
                                    "        (uintptr_t)argument_%u_result - (uintptr_t)result < sizeof(*result))\n"
                                    "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index);
                unsigned previous_index = 0;
                for (Binding *previous = function->parameters; previous != parameter; previous = previous->next, ++previous_index)
                    if (library_buffer_parameter(previous))
                        fprintf(output, "    if ((uintptr_t)argument_%u_result <= (uintptr_t)argument_%u_result ?\n"
                                        "        (uintptr_t)argument_%u_result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result) :\n"
                                        "        (uintptr_t)argument_%u_result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result))\n"
                                        "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                                index, previous_index, previous_index, index, index,
                                index, previous_index, previous_index);
                    else if (library_array_output(previous))
                        library_output_overlap_check(output,
                                emit_c_format("argument_%u_result", index),
                                emit_c_format("argument_%u_result", previous_index));
            } else if (parameter->type == CHAR4)
                fprintf(output, "    if (!vo_char4_valid(argument_%u)) return VO4_LIBRARY_INVALID_ARGUMENT;\n", index);
            else if (struct_for_type(parameter->type)) {
                if (parameter->library_struct_pointer)
                    fprintf(output, "    if (!argument_%u) return VO4_LIBRARY_INVALID_ARGUMENT;\n", index);
                fprintf(output, "    if (!%s(%sargument_%u)) return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        library_struct_helper(struct_for_type(parameter->type), "valid"),
                        parameter->library_struct_pointer ? "*" : "", index);
            }
            else if (parameter->type == TEXT)
                fprintf(output, "    if (!argument_%u && argument_%u_length) return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                                "    size_t bad_%u;\n"
                                "    if (!vo_string_valid_utf8((VoString){(const char *)argument_%u, argument_%u_length, 0}, &bad_%u))\n"
                                "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_array_output(parameter))
                fprintf(output, "    if (argument_%u_result->data || argument_%u_result->length ||\n"
                                "        argument_%u_result->element_size || argument_%u_result->_token)\n"
                                "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (copy_plan || !library_array_copyback(parameter))
                continue;
            const char *overlap = library_ranges_overlap_name();
            if (function->type != VOID)
                fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                "                               result, sizeof(*result)))\n"
                                "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        overlap, index, index, index);
            unsigned other_index = 0;
            for (Binding *other = function->parameters; other; other = other->next, ++other_index) {
                if (other == parameter)
                    continue;
                if (other->library_struct_pointer == 2)
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u, sizeof(*argument_%u)))\n"
                                    "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index);
                else if (library_buffer_parameter(other))
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u_result, sizeof(*argument_%u_result)))\n"
                                    "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index);
                else if (library_array_copyback(other) && other_index < index)
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u, argument_%u_length * sizeof(*argument_%u)))\n"
                                    "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index, other_index);
            }
        }
        fputs("    int entered = vo_library_context_enter(context);\n"
              "    if (entered != VO4_LIBRARY_OK) return entered;\n"
              "    call_state = calloc(1, sizeof(*call_state));\n"
              "    if (!call_state) {\n"
              "        vo_library_context_leave(context);\n"
              "        return VO4_LIBRARY_FAILED;\n"
              "    }\n"
              "    volatile int status = VO4_LIBRARY_OK;\n", output);
        if (copy_plan)
            emit_copyback_preflight(output, function);
        fputs("    jmp_buf fatal_boundary;\n"
              "    context->runtime.fatal_boundary = &fatal_boundary;\n"
              "    if (setjmp(fatal_boundary)) {\n"
              "        status = VO4_LIBRARY_FATAL;\n"
              "    } else {\n"
              "        VoExceptionFrame exception;\n"
              "        vo_exception_frame_push(&exception, NULL);\n"
              "        if (setjmp(exception.target)) {\n"
              "            vo_exception_frame_pop(&exception);\n"
              "            if (!vo_pending_exception) vo_exception_forward();\n"
              "            if (vo_pending_exception->emergency_message) vo_exception_forward();\n"
              "            context->error = (VoLibraryError){vo_pending_exception->name, vo_pending_exception->path, vo_pending_exception->line};\n"
              "            vo_exception_record_drop(&vo_pending_exception);\n"
              "            status = VO4_LIBRARY_EXCEPTION;\n"
              "        } else {\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "            call_state->buffer_%u = vo_native_buffer_new(&call_state->owner_%u, (int64_t)argument_%u_length);\n"
                                "            if (argument_%u_length) memcpy(call_state->buffer_%u->bytes, argument_%u, argument_%u_length);\n",
                        index, index, index, index, index, index, index);
            else if (parameter->type == TEXT)
                fprintf(output, "            vo_track_text(&call_state->owner_%u, &call_state->text_%u);\n"
                                "            vo_string_append(&call_state->text_%u, (VoString){(const char *)argument_%u, argument_%u_length, 0});\n",
                        index, index, index, index, index);
            else if (library_collection_output(parameter)) {
                int tag = parameter->list_type;
                if (library_general_list(tag))
                    fprintf(output, "            vo_list_new_stored(&call_state->array_owner_%u, %s);\n",
                            index, emit_c_lowering_list_storage_arguments(tag));
                else if (map_or_set_tag(tag))
                    fprintf(output, "            vo_map_new_owner(&call_state->array_owner_%u, &vo_map_type_%d);\n",
                            index, -tag);
                else
                    fprintf(output, "            vo_list_new_owner(&call_state->array_owner_%u, &%s_type);\n",
                            index, emit_c_child_symbol(NULL, tag));
                fprintf(output, "            vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                                "            call_state->array_handle_%u = vo_weak_from_owner(call_state->array_owner_%u.object);\n",
                        index, index, index, index);
            } else if (library_array_output(parameter)) {
                Type element = library_array_element(parameter);
                if (library_nested_array(parameter))
                    fprintf(output,
                            "            call_state->array_list_%u = vo_list_new_owner(&call_state->array_owner_%u, &vo_embedded_list_type);\n"
                            "            vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "            call_state->array_handle_%u = vo_weak_from_owner((VoObject *)call_state->array_list_%u);\n",
                            index, index, index, index, index, index);
                else {
                    fprintf(output,
                            "            call_state->array_list_%u = vo_list_new_stored(&call_state->array_owner_%u, sizeof(%s), %s);\n"
                            "            vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "            call_state->array_handle_%u = vo_weak_from_owner((VoObject *)call_state->array_list_%u);\n",
                            index, index, emit_c_type(element), element == TEXT ? "vo_list_drop_text" : "NULL",
                            index, index, index, index);
                }
            } else if (library_collection_input(parameter)) {
                fprintf(output, "            if (argument_%u) {\n"
                                "                if (!%s_copy(&call_state->array_owner_%u, argument_%u, argument_%u_length)) {\n"
                                "                    vo_exception_frame_pop(&exception);\n"
                                "                    vo_cleanup_to(NULL);\n"
                                "                    status = VO4_LIBRARY_INVALID_ARGUMENT;\n"
                                "                    goto input_rejected;\n"
                                "                }\n"
                                "                vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                                "                call_state->array_handle_%u = vo_weak_from_owner(call_state->array_owner_%u.object);\n"
                                "            }\n",
                        index, input_name(function, index, 0), index, index, index, index, index, index, index);
            } else if (library_array_parameter(parameter)) {
                Type element = library_array_element(parameter);
                StructType *structure = struct_for_type(element);
                if (library_nested_array(parameter)) {
                    fprintf(output,
                            "            if (argument_%u) {\n"
                            "                call_state->array_list_%u = vo_list_new_owner(&call_state->array_owner_%u, &vo_embedded_list_type);\n"
                            "                vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "                call_state->array_handle_%u = vo_weak_from_owner((VoObject *)call_state->array_list_%u);\n"
                            "                for (size_t row_%u = 0; row_%u < argument_%u_length; ++row_%u) {\n"
                            "                    vo_require_embedded(vo_list_append(call_state->array_list_%u, NULL));\n"
                            "                    VoEmbeddedList *nested_row_%u = (VoEmbeddedList *)call_state->array_list_%u->items[row_%u];\n"
                            "                    vo_list_configure_storage(nested_row_%u, sizeof(int32_t), NULL);\n"
                            "                    for (size_t item_%u = 0; item_%u < argument_%u[row_%u].length; ++item_%u) {\n"
                            "                        int32_t array_value_%u = argument_%u[row_%u].data[item_%u];\n"
                            "                        vo_require_list(vo_list_add_stored(nested_row_%u, &array_value_%u));\n"
                            "                    }\n"
                            "                }\n"
                            "            }\n",
                            index, index, index, index, index, index, index,
                            index, index, index, index, index,
                            index, index, index, index,
                            index, index, index, index, index,
                            index, index, index, index,
                            index, index);
                } else {
                    fprintf(output,
                        "            if (argument_%u) {\n"
                        "                call_state->array_list_%u = vo_list_new_stored(&call_state->array_owner_%u, sizeof(%s), %s);\n"
                        "                vo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                        "                call_state->array_handle_%u = vo_weak_from_owner((VoObject *)call_state->array_list_%u);\n"
                        "                for (size_t item_%u = 0; item_%u < argument_%u_length; ++item_%u) {\n",
                        index, index, index, emit_c_type(element), element == TEXT ? "vo_list_drop_text" : "NULL",
                        index, index, index, index,
                        index, index, index, index);
                if (element == TEXT)
                    fprintf(output, "                    VoString empty_%u = {0};\n"
                                    "                    vo_require_list(vo_list_add_stored(call_state->array_list_%u, &empty_%u));\n"
                                    "                    vo_string_append((VoString *)vo_list_stored_at(call_state->array_list_%u, item_%u),\n"
                                    "                        (VoString){(const char *)argument_%u[item_%u].data, argument_%u[item_%u].length, 0});\n",
                            index, index, index, index, index, index, index, index, index);
                else if (structure)
                    fprintf(output, "                    %s array_value_%u = %s(argument_%u[item_%u]);\n"
                                    "                    vo_require_list(vo_list_add_stored(call_state->array_list_%u, &array_value_%u));\n",
                            emit_c_type(element), index,
                            library_struct_helper(structure, "to_internal"),
                            index, index, index, index);
                else
                    fprintf(output, "                    %s array_value_%u = argument_%u[item_%u];\n"
                                    "                    vo_require_list(vo_list_add_stored(call_state->array_list_%u, &array_value_%u));\n",
                            emit_c_type(element), index, index, index, index, index);
                fputs("                }\n            }\n", output);
                }
            }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            StructType *structure = struct_for_type(parameter->type);
            if (structure && structure->managed)
                fprintf(output, "            %s converted_%u = {0}; VoOwner guard_%u;\n"
                                "            vo_track_value(&guard_%u, &converted_%u, %s, NULL);\n"
                                "            if (!%s(&converted_%u, %sargument_%u)) {\n"
                                "                vo_exception_frame_pop(&exception);\n"
                                "                vo_cleanup_to(NULL);\n"
                                "                status = VO4_LIBRARY_INVALID_ARGUMENT;\n"
                                "                goto input_rejected;\n"
                                "            }\n",
                        emit_c_type(parameter->type), index, index, index, index,
                        emit_c_struct_helper(parameter->type, "vo_struct_drop_"),
                        library_struct_helper(structure, "read"), index,
                        parameter->library_struct_pointer ? "*" : "", index);
            else if (structure)
                fprintf(output, "            %s converted_%u = %s(%sargument_%u);\n",
                        emit_c_type(parameter->type),
                        index, library_struct_helper(structure, "to_internal"),
                        parameter->library_struct_pointer ? "*" : "", index);
        }
        fputs("            context->error = (VoLibraryError){0};\n", output);
        if (function->type != VOID)
            fprintf(output, "            %s value = ", emit_c_type(function->type));
        else
            fputs("            ", output);
        fprintf(output, "%s(", emit_c_has_library_inout(function) ?
                emit_c_inout_name(function) : emit_c_function_name(function));
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (struct_for_type(parameter->type))
                fprintf(output, "%sconverted_%u", index ? ", " : "", index);
            else if (library_array_parameter(parameter))
                fprintf(output, "%scall_state->array_handle_%u", index ? ", " : "", index);
            else
                fprintf(output, "%s%s_%u", index ? ", " : "",
                        library_buffer_parameter(parameter) ? "call_state->buffer" :
                        parameter->type == TEXT ? "call_state->text" : "argument", index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (parameter->library_struct_pointer == 2)
                fprintf(output, ", &converted_%u", index);
        fputs(");\n            vo_exception_frame_pop(&exception);\n", output);
        if (managed)
            fprintf(output, "            VoOwner result_guard;\n"
                            "            vo_track_value(&result_guard, &value, %s, NULL);\n",
                    emit_c_struct_helper(managed->type, "vo_struct_drop_"));
        fputs("            if (status == VO4_LIBRARY_OK) {\n", output);
        if (managed) {
            const char *pack = library_struct_helper(managed, "pack");
            fprintf(output,
                    "            size_t total = sizeof(*result->data), used = total;\n"
                    "            VoLibraryArray *entry = calloc(1, sizeof(*entry));\n"
                    "            call_state->managed_result = entry;\n"
                    "            if (!entry || !%s(&value, NULL, NULL, SIZE_MAX, &total))\n"
                    "                status = VO4_LIBRARY_FAILED;\n"
                    "            else {\n"
                    "                entry->data = calloc(1, total);\n"
                    "                entry->length = 1;\n"
                    "                entry->element_size = sizeof(*result->data);\n"
                    "                entry->element_type = %d;\n"
                    "                if (!entry->data || !%s(&value, entry->data, entry->data, total, &used) || used != total)\n"
                    "                    status = VO4_LIBRARY_FAILED;\n"
                    "                else status = vo_library_array_next_token(&entry->token);\n"
                    "            }\n", pack, 0x10000000 + managed->type, pack);
        }
        if (function->type == TEXT)
            fputs("                status = vo_library_buffer_copy(&call_state->staged_text_result, value.bytes, value.length);\n"
                  "                vo_string_release(&value);\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "                if (status == VO4_LIBRARY_OK)\n"
                                "                    status = vo_library_buffer_copy(&call_state->staged_buffer_%u, call_state->buffer_%u->bytes, call_state->buffer_%u->length);\n",
                        index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (!library_array_copyback(parameter))
                continue;
            if (library_collection_copyback(parameter)) {
                fprintf(output, "                if (!status && argument_%u && !%s_stage(plan,\n"
                                "                    call_state->array_owner_%u.object, argument_%u, argument_%u_length))\n"
                                "                    status = VO4_LIBRARY_FAILED;\n",
                        index, input_name(function, index, 0), index, index, index);
                continue;
            }
            Type element = library_array_element(parameter);
            StructType *structure = struct_for_type(element);
            fprintf(output, "                if (argument_%u &&\n"
                            "                    vo_list_count(call_state->array_list_%u) != (int64_t)argument_%u_length)\n"
                            "                    status = VO4_LIBRARY_FAILED;\n"
                            "                if (status == VO4_LIBRARY_OK && argument_%u_length) {\n"
                            "                    call_state->array_copy_%u = malloc(argument_%u_length * sizeof(*argument_%u));\n"
                            "                    if (!call_state->array_copy_%u) status = VO4_LIBRARY_FAILED;\n"
                            "                }\n"
                            "                if (status == VO4_LIBRARY_OK && argument_%u_length) {\n"
                            "                    for (size_t item_%u = 0; item_%u < argument_%u_length; ++item_%u) {\n",
                    index, index, index, index, index, index, index, index, index, index,
                    index, index, index);
            if (structure)
                fprintf(output, "                        %s public_value_%u = %s(*(const %s *)vo_list_stored_at(call_state->array_list_%u, item_%u));\n",
                        library_array_element_c_type(element, 0), index,
                        library_struct_helper(structure, "to_public"),
                        emit_c_type(element), index, index);
            else
                fprintf(output, "                        %s public_value_%u = *(const %s *)vo_list_stored_at(call_state->array_list_%u, item_%u);\n",
                        library_array_element_c_type(element, 0), index,
                        emit_c_type(element), index, index);
            if (structure)
                fprintf(output, "                        if (!%s(public_value_%u)) status = VO4_LIBRARY_FAILED;\n",
                        library_struct_helper(structure, "valid"), index);
            else if (element == CHAR4)
                fprintf(output, "                        if (!vo_char4_valid(public_value_%u)) status = VO4_LIBRARY_FAILED;\n",
                        index);
            fprintf(output, "                        if (status == VO4_LIBRARY_OK)\n"
                            "                            ((%s *)call_state->array_copy_%u)[item_%u] = public_value_%u;\n"
                            "                    }\n"
                            "                }\n",
                    library_array_element_c_type(element, 0), index, index, index);
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (!library_array_output(parameter))
                continue;
            if (library_collection_output(parameter)) {
                const char *prefix = output_prefix_for(parameter);
                fprintf(output,
                        "                if (status == VO4_LIBRARY_OK) {\n"
                        "                    VoObject *root = call_state->array_owner_%u.object;\n"
                        "                    size_t total = 0, used = 0;\n"
                        "                    VoLibraryArray *entry = calloc(1, sizeof(*entry));\n"
                        "                    call_state->array_result_entry_%u = entry;\n"
                        "                    if (!entry || !%s_0_pack(root, NULL, SIZE_MAX, &total, NULL, NULL))\n"
                        "                        status = VO4_LIBRARY_FAILED;\n"
                        "                    else {\n"
                        "                        entry->data = total ? malloc(total) : NULL;\n"
                        "                        call_state->array_result_data_%u = entry->data;\n"
                        "                        entry->length = ((%s *)root)->count;\n"
                        "                        entry->element_size = sizeof(*argument_%u_result->data);\n"
                        "                        entry->element_type = %d;\n"
                        "                        if ((total && !entry->data) ||\n"
                        "                            !%s_0_pack(root, entry->data, total, &used, NULL, NULL) || used != total)\n"
                        "                            status = VO4_LIBRARY_FAILED;\n"
                        "                        else status = vo_library_array_next_token(&entry->token);\n"
                        "                    }\n"
                        "                }\n",
                        index, index, prefix, index, map_or_set_tag(parameter->list_type) ? "VoValueMap" : "VoEmbeddedList",
                        index, library_array_registry_type(parameter), prefix);
                continue;
            }
            Type element = library_array_element(parameter);
            StructType *structure = struct_for_type(element);
            const char *public_type = library_array_element_c_type(element, 0);
            if (library_nested_array(parameter)) {
                fprintf(output,
                        "                if (status == VO4_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                        "                    if (!call_state->array_result_entry_%u) status = VO4_LIBRARY_FAILED;\n"
                        "                }\n"
                        "                if (status == VO4_LIBRARY_OK)\n"
                        "                    status = %s(call_state->array_list_%u,\n"
                        "                        &call_state->array_result_data_%u);\n"
                        "                if (status == VO4_LIBRARY_OK)\n"
                        "                    status = vo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                        "                if (status == VO4_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u->data = call_state->array_result_data_%u;\n"
                        "                    call_state->array_result_entry_%u->length = call_state->array_list_%u->count;\n"
                        "                    call_state->array_result_entry_%u->element_size = sizeof(%s);\n"
                        "                    call_state->array_result_entry_%u->element_type = %d;\n"
                        "                }\n",
                        index, index, index, library_nested_array_helper_name(),
                        index, index, index, index, index, index, index, index,
                        library_nested_row_type_name(0), index,
                        library_array_registry_type(parameter));
                continue;
            }
            if (element == TEXT) {
                fprintf(output,
                        "                if (status == VO4_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                        "                    if (!call_state->array_result_entry_%u) status = VO4_LIBRARY_FAILED;\n"
                        "                }\n"
                        "                if (status == VO4_LIBRARY_OK)\n"
                        "                    status = vo_library_string_array_copy(call_state->array_list_%u, &call_state->array_result_data_%u);\n"
                        "                if (status == VO4_LIBRARY_OK)\n"
                        "                    status = vo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                        "                if (status == VO4_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u->data = call_state->array_result_data_%u;\n"
                        "                    call_state->array_result_entry_%u->length = call_state->array_list_%u->count;\n"
                        "                    call_state->array_result_entry_%u->element_size = sizeof(vo4_string_view);\n"
                        "                    call_state->array_result_entry_%u->element_type = %d;\n"
                        "                }\n",
                        index, index, index, index, index, index, index, index,
                        index, index, index, index, element);
                continue;
            }
            fprintf(output,
                    "                int64_t array_count_%u = vo_list_count(call_state->array_list_%u);\n"
                    "                if (array_count_%u < 0 || (uint64_t)array_count_%u >\n"
                    "                    (uint64_t)(SIZE_MAX / sizeof(%s))) status = VO4_LIBRARY_FAILED;\n"
                    "                if (status == VO4_LIBRARY_OK) {\n"
                    "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                    "                    if (!call_state->array_result_entry_%u) status = VO4_LIBRARY_FAILED;\n"
                    "                }\n"
                    "                if (status == VO4_LIBRARY_OK && array_count_%u) {\n"
                    "                    call_state->array_result_data_%u = malloc((size_t)array_count_%u * sizeof(%s));\n"
                    "                    if (!call_state->array_result_data_%u) status = VO4_LIBRARY_FAILED;\n"
                    "                }\n"
                    "                if (status == VO4_LIBRARY_OK) {\n"
                    "                    for (int64_t item_%u = 0; item_%u < array_count_%u; ++item_%u) {\n",
                    index, index, index, index, public_type, index, index, index,
                    index, index, index, public_type, index, index, index, index, index);
            if (structure)
                fprintf(output,
                        "                        %s public_value_%u = %s(*(const %s *)vo_list_stored_at(call_state->array_list_%u, (size_t)item_%u));\n",
                        public_type, index, library_struct_helper(structure, "to_public"),
                        emit_c_type(element), index, index);
            else
                fprintf(output,
                        "                        %s public_value_%u = *(const %s *)vo_list_stored_at(call_state->array_list_%u, (size_t)item_%u);\n",
                        public_type, index, emit_c_type(element), index, index);
            if (structure)
                fprintf(output, "                        if (!%s(public_value_%u)) status = VO4_LIBRARY_FAILED;\n",
                        library_struct_helper(structure, "valid"), index);
            else if (element == CHAR4)
                fprintf(output, "                        if (!vo_char4_valid(public_value_%u)) status = VO4_LIBRARY_FAILED;\n",
                        index);
            fprintf(output,
                    "                        if (status == VO4_LIBRARY_OK)\n"
                    "                            ((%s *)call_state->array_result_data_%u)[item_%u] = public_value_%u;\n"
                    "                        else break;\n"
                    "                    }\n"
                    "                }\n"
                    "                if (status == VO4_LIBRARY_OK) {\n"
                    "                    status = vo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                    "                    if (status == VO4_LIBRARY_OK) {\n"
                    "                        call_state->array_result_entry_%u->data = call_state->array_result_data_%u;\n"
                    "                        call_state->array_result_entry_%u->length = (size_t)array_count_%u;\n"
                    "                        call_state->array_result_entry_%u->element_size = sizeof(%s);\n"
                    "                        call_state->array_result_entry_%u->element_type = %d;\n"
                    "                    }\n"
                    "                }\n",
                    public_type, index, index, index, index, index, index, index,
                    index, index, public_type, index, element);
        }
        fputs("            vo_cleanup_to(NULL);\n", output);
        if (function->type == CHAR4)
            fputs("            if (status == VO4_LIBRARY_OK && !vo_char4_valid(value))\n"
                  "                status = VO4_LIBRARY_FAILED;\n", output);
        else if (!managed && struct_for_type(function->type)) {
            StructType *structure = struct_for_type(function->type);
            fprintf(output, "            %s staged_struct_result = %s(value);\n"
                            "            if (status == VO4_LIBRARY_OK && !%s(staged_struct_result))\n"
                            "                status = VO4_LIBRARY_FAILED;\n",
                    library_image_struct_type(structure),
                    library_struct_helper(structure, "to_public"),
                    library_struct_helper(structure, "valid"));
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (parameter->library_struct_pointer == 2) {
                StructType *structure = struct_for_type(parameter->type);
                fprintf(output, "            %s staged_struct_%u = %s(converted_%u);\n"
                                "            if (status == VO4_LIBRARY_OK && !%s(staged_struct_%u))\n"
                                "                status = VO4_LIBRARY_FAILED;\n",
                        library_image_struct_type(structure), index,
                        library_struct_helper(structure, "to_public"), index,
                        library_struct_helper(structure, "valid"), index);
            }
        fputs("            if (status == VO4_LIBRARY_OK) {\n", output);
        if (function->type == TEXT)
            fputs("                *result = call_state->staged_text_result;\n"
                  "                call_state->staged_text_result = (VoLibraryBuffer){0};\n", output);
        else if (managed)
            fprintf(output, "                entry->next = context->arrays;\n"
                            "                context->arrays = entry;\n"
                            "                *result = (%s){entry->data, entry->token};\n"
                            "                call_state->managed_result = NULL;\n", managed_result_type(managed));
        else if (struct_for_type(function->type))
            fputs("                *result = staged_struct_result;\n", output);
        else if (function->type != VOID)
            fputs("                *result = value;\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "                *argument_%u_result = call_state->staged_buffer_%u;\n"
                                "                call_state->staged_buffer_%u = (VoLibraryBuffer){0};\n",
                        index, index, index);
            else if (parameter->library_struct_pointer == 2)
                fprintf(output, "                *argument_%u = staged_struct_%u;\n", index, index);
            else if (library_array_copyback(parameter) && !library_collection_copyback(parameter))
                fprintf(output, "                if (argument_%u_length)\n"
                                "                    memcpy(argument_%u, call_state->array_copy_%u,\n"
                                "                           argument_%u_length * sizeof(*argument_%u));\n",
                        index, index, index, index, index);
            else if (library_array_output(parameter))
                fprintf(output,
                        "                call_state->array_result_entry_%u->next = context->arrays;\n"
                        "                context->arrays = call_state->array_result_entry_%u;\n"
                        "                *argument_%u_result = (%s){call_state->array_result_entry_%u->data,\n"
                        "                    call_state->array_result_entry_%u->length,\n"
                        "                    call_state->array_result_entry_%u->element_size,\n"
                        "                    call_state->array_result_entry_%u->token};\n"
                        "                call_state->array_result_data_%u = NULL;\n"
                        "                call_state->array_result_entry_%u = NULL;\n",
                        index, index, index, library_array_type_name_for(parameter, 0),
                        index, index, index, index, index, index);
        fputs("            }\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_array_copyback(parameter))
                fprintf(output, "            free(call_state->array_copy_%u);\n"
                                "            call_state->array_copy_%u = NULL;\n", index, index);
        fputs("            } else {\n"
              "                vo_cleanup_to(NULL);\n"
              "            }\n", output);
        fputs("        }\n"
              "    }\n", output);
        for (Binding *p = function->parameters; p; p = p->next)
            if (library_collection_input(p) || emit_c_managed_struct(p->type)) {
                fputs("input_rejected: ;\n", output);
                break;
            }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (library_array_copyback(parameter))
                fprintf(output, "    free(call_state->array_copy_%u);\n", index);
            if (library_array_output(parameter))
                fprintf(output, "    free(call_state->array_result_data_%u);\n"
                                "    free(call_state->array_result_entry_%u);\n", index, index);
            if (library_buffer_parameter(parameter))
                fprintf(output, "    free(call_state->staged_buffer_%u.data);\n", index);
        }
        if (function->type == TEXT)
            fputs("    free(call_state->staged_text_result.data);\n", output);
        if (copy_plan)
            fputs("    vo_copy_finish(plan, status == VO4_LIBRARY_OK);\n", output);
        if (managed)
            fputs("    if (call_state->managed_result) {\n"
                  "        free(call_state->managed_result->data);\n"
                  "        free(call_state->managed_result);\n"
                  "    }\n", output);
        fputs("    if (vo_owners || vo_exception_frames || vo_pending_exception ||\n"
              "        vo_catch_context || vo_pending_expirations) abort();\n"
              "    context->runtime.fatal_boundary = NULL;\n"
              "    free(call_state);\n"
              "    vo_library_context_leave(context);\n"
              "    return status;\n"
              "}\n", output);
    }
    fputs("#endif\n", output);
}

static void emit_native_string_arrays(FILE *out, int vectors, int depth) {
    if (vectors)
        fputs("static void *vo_native_cstring_vector(VoEmbeddedList *list) {\n"
              "    if (list->count >= SIZE_MAX / sizeof(const char *)) vo_string_failure();\n"
              "    size_t total = (list->count + 1) * sizeof(const char *);\n"
              "    for (size_t i = 0; i < list->count; ++i) {\n"
              "        VoString s = *(VoString *)vo_list_stored_at(list, i);\n"
              "        if (s.length >= SIZE_MAX - total) vo_string_failure();\n"
              "        if (s.length && memchr(s.bytes, 0, s.length)) {\n"
              "            fputs(\"VO4 C string contains NUL\\n\", stderr); vo_cleanup_and_exit();\n"
              "        }\n"
              "        total += s.length + 1;\n"
              "    }\n"
              "    const char **items = malloc(total);\n"
              "    if (!items) vo_string_failure();\n"
              "    char *bytes = (char *)(items + list->count + 1);\n"
              "    for (size_t i = 0; i < list->count; ++i) {\n"
              "        VoString s = *(VoString *)vo_list_stored_at(list, i);\n"
              "        items[i] = bytes;\n"
              "        if (s.length) memcpy(bytes, s.bytes, s.length);\n"
              "        bytes[s.length] = 0; bytes += s.length + 1;\n"
              "    }\n"
              "    items[list->count] = NULL;\n"
              "    return items;\n"
              "}\n", out);
    for (int d = 1; d <= depth; ++d) {
        emit_pack_level(out, d == 1 ? value_list_type(TEXT) : LIST_EMBED,
                        emit_c_format("vo_native_utf8_%d", d),
                        emit_c_format("struct vo4_utf8_view_%d", d),
                        d > 1 ? emit_c_format("vo_native_utf8_%d", d - 1) : NULL);
    }
}

/* References come from resolved operations, including implicit native
   releases and escaped function values. The compiler arena owns the graph. */
void emit_c_edge(Function *caller, Function *target) {
    if (caller->references && caller->references->target == target) return;
    EmitReference *ref = allocate(sizeof(*ref));
    *ref = (EmitReference){target, caller->references};
    caller->references = ref;
}

static void enqueue(EmitCContext *ctx, Function *fn) {
    if (fn->reachable) return;
    fn->reachable = 1;
    fn->pending = ctx->pending;
    ctx->pending = fn;
}

void emit_c_reference(EmitCContext *ctx, Function *target) {
    if (!target || target == ctx->current_function) return;
    if (!ctx->current_function || ctx->static_initializer)
        enqueue(ctx, target);
    else
        emit_c_edge(ctx->current_function, target);
}

static void record_dispatch(EmitCContext *ctx, Function *root) {
    EmitBody *body = allocate(sizeof(*body));
    *body = (EmitBody){.function = root, .begin = ftell(ctx->output), .next = ctx->bodies};
    ctx->bodies = body;
    emit_c_virtual_dispatch(ctx->output, root);
    body->end = ftell(ctx->output);
    if (body->begin < 0 || body->end < body->begin)
        fail("cannot measure virtual dispatch");
}

static const char *select_functions(EmitCContext *ctx, Vo4SourceBuild *build) {
    int rooted = 0;
    for (Function *fn = vo4_context->functions; fn; fn = fn->next) {
        if (fn->external) continue;
        if (emit_c_is_entry(fn) || library_export(fn)) {
            enqueue(ctx, fn);
            rooted = 1;
        }
        if (!fn->owner && !fn->struct_owner && token_module(fn->name) == vo4_context->entry_module)
            for (size_t i = 0; i < sizeof(ios_callbacks) / sizeof(ios_callbacks[0]); i++)
                if (equal(fn->name.text, ios_callbacks[i].function_name)) enqueue(ctx, fn);
    }
    /* A C fragment without entry points can be called by its host. */
    if (!rooted) {
        for (EmitBody *b = ctx->bodies; b; b = b->next) enqueue(ctx, b->function);
        for (Function *fn = vo4_context->functions; fn; fn = fn->next) enqueue(ctx, fn);
    }
    while (ctx->pending) {
        Function *fn = ctx->pending;
        ctx->pending = fn->pending;
        if (fn->virtual_root) enqueue(ctx, fn->virtual_root);
        for (EmitReference *ref = fn->references; ref; ref = ref->next)
            enqueue(ctx, ref->target);
        if (source_external(fn)) token_module(fn->name)->native_used = 1;
    }
    for (EmitBody *b = ctx->bodies; b; b = b->next)
        if (b->function->reachable) ctx->features |= b->features;
    for (Module *m = first_module(); m; m = m->next)
        if (m->ready_provider && m->raise_error->reachable) m->native_used = 1;
    const char *late_source = compiler_select_sources(build);
    /* Identical copies may share C code. Conflicting definitions must never
       silently select an implementation based on module traversal order. */
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->ready_provider || !m->native_used) continue;
        if (!m->native_source || !*m->native_source) {
            locate(m->ready_origin);
            fail("native.readiness provider '%s' requires an inline native source", m->ready_provider);
        }
        for (Module *n = m->next; n; n = n->next) {
            if (!n->native_used || !n->ready_provider || !equal(m->ready_provider, n->ready_provider)) continue;
            if (!m->native_source || !n->native_source || !equal(m->native_source, n->native_source)) {
                locate(n->ready_origin);
                fail("conflicting native.readiness provider '%s'", m->ready_provider);
            }
            n->native_used = 0;
        }
    }
    return late_source;
}

static void copy_range(FILE *bodies, FILE *output, long begin, long end) {
    if (begin == end) return;
    if (begin > end || fseek(bodies, begin, SEEK_SET))
        fail("could not read temporary C output");
    char buffer[8192];
    while (begin < end) {
        size_t size = end - begin > (long)sizeof(buffer) ? sizeof(buffer) : (size_t)(end - begin);
        if (fread(buffer, 1, size, bodies) != size || fwrite(buffer, 1, size, output) != size)
            fail("could not copy generated C function bodies");
        begin += (long)size;
    }
}

static const void *provider(Token name) {
    Module *m = token_module(name);
    return m ? (m->standard_source ? m->standard_source : m->package) : NULL;
}

/* Keep explicit host ABI checks and imported C layouts. Only package-owned
   declarations can drop their corresponding package link inputs. */
static int needs_declaration(Function *fn) {
    return fn->external && !source_external(fn) && (fn->reachable || !provider(fn->name));
}

static int needs_native_units(const void *owner) {
    for (Module *m = first_module(); m; m = m->next)
        if (m->native_used && (m->standard_source ? m->standard_source : m->package) == owner)
            return 1;
    return 0;
}

static int uses_native_symbol(void *owner, const char *name) {
    int declared = 0;
    /* Duplicate readiness providers share one implementation. Select the
       union of their live callbacks before comparing the source buffers. */
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->ready_provider || (m->standard_source ? m->standard_source : m->package) != owner) continue;
        if (ready_declares(m, name)) declared = 1;
        for (Module *n = first_module(); n; n = n->next)
            if (n->native_used && n->ready_provider && equal(m->ready_provider, n->ready_provider) &&
                compiler_uses_helper(n->ready_uses, name)) return 1;
    }
    for (Function *fn = vo4_context->functions; fn; fn = fn->next)
        if (fn->external && equal(fn->name.text, name) && provider(fn->name) == owner) {
            if (fn->reachable) return 1;
            declared = 1;
        }
    for (StructType *s = vo4_context->structs; s; s = s->next)
        if (s->native_struct && provider(s->name) == owner && equal(s->name.text, name)) return 1;
    return declared ? 0 : -1;
}

static int needs_native_paths(const void *owner) {
    for (Function *fn = vo4_context->functions; fn; fn = fn->next)
        if (needs_declaration(fn) && provider(fn->name) == owner) return 1;
    for (StructType *s = vo4_context->structs; s; s = s->next)
        if (s->native_struct && provider(s->name) == owner) return 1;
    return 0;
}

void emit_program(Vo4SourceBuild *build) {
    EmitCContext context = {0};
    EmitCContext *ctx = &context;
    /* Lowering discovers closure classes and callback adapters
       needed by the declaration section. */
    FILE *bodies;
    long body_size = 0;
    flow_invalidate_receiver();
    bodies = open_function_output();
    ctx->output = bodies;
    emit_c_lower_program_functions(ctx);
    body_size = ftell(bodies);
    EmitBody *functions_start = ctx->bodies;
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                record_dispatch(ctx, method);
    for (Function *function = vo4_context->functions; function; function = function->next)
        if (function->generic_origin && function->virtual_root == function)
            record_dispatch(ctx, function);
    /* All virtual targets are known before effects and reachability are finalized. */
    for (EmitBody *b = functions_start; b; b = b->next)
        if (b->resource_body) check_resource_flow(b->function, b->resource_body, emit_c_resource_targets);
    emit_c_check_suspension(ctx);
    emit_c_check_static_cycles();
    build->uses_symbol = uses_native_symbol;
    const char *late_source = select_functions(ctx, build);
    build->needs_native = needs_native_paths;
    build->needs_units = needs_native_units;
    if (build->prepare && !build->prepare(build, build->prepare_context))
        fail("cannot prepare native build inputs");
    FILE *destination = build->generated, *external_declarations = build->declarations;
    FILE *external_symbols = build->symbols, *library_header = build->library_header;
    int string_depth = 0, string_vectors = 0;
    for (Function *function = vo4_context->functions; function; function = function->next)
        if (function->external && (function->reachable || needs_declaration(function)))
            for (Binding *p = function->parameters; p; p = p->next) {
                if (p->native_string_depth > string_depth)
                    string_depth = p->native_string_depth;
                if (p->native_string_depth < 0)
                    string_vectors = 1;
            }
    int has_native_structs = string_depth != 0;
    if (string_depth && external_declarations) {
        fputs("#define VO4_NEEDS_NATIVE_STRUCT_HEADERS 1\n", external_declarations);
        for (int d = 1; d <= string_depth; ++d)
            fprintf(external_declarations, "struct vo4_utf8_view_%d;\n", d);
    }
    for (StructType *structure = vo4_context->structs; structure; structure = structure->next)
        if (structure->native_struct) {
            if (!external_declarations)
                fail("C structs require native header validation");
            if (!has_native_structs)
                fputs("#define VO4_NEEDS_NATIVE_STRUCT_HEADERS 1\n", external_declarations);
            has_native_structs = 1;
            fprintf(external_declarations, "struct %s;\n", structure->name.text);
        }
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!needs_declaration(function)) continue;
        if (!external_declarations) {
            locate(function->name);
            fail("external functions are not available until C header and library validation is implemented");
        }
        {
            ctx->output = external_declarations;
            if (string_sink_result(function))
                fputs("struct vo4_string_sink;\n", ctx->output);
            for (Binding *p = function->parameters; p; p = p->next)
                if (p->type == TEXT) {
                    fputs("struct vo4_utf8_view;\n", ctx->output);
                    break;
                }
            fputs("extern ", ctx->output);
            emit_c_signature(ctx->output, function);
            fputs(";\n", ctx->output);
            if (emit_c_has_library_inout(function)) {
                emit_c_inout_signature(ctx->output, function);
                fputs(";\n", ctx->output);
            }
            fprintf(external_symbols, "%s %u %d\n", function->name.text,
                    parameter_count(function) + string_sink_result(function), function->reachable && function->external_called);
        }
    }
    if (external_declarations)
        emit_native_transfer_literal_checks(external_declarations, 1);
    if (has_native_structs) {
        fputs("#ifdef VO4_NATIVE_STRUCT_CHECKS\n", external_declarations);
        for (int d = 1; d <= string_depth; ++d) {
            const char *tag = emit_c_format("vo4_utf8_view_%d", d);
            const char *element = d == 1 ? "unsigned char" : emit_c_format("struct vo4_utf8_view_%d", d - 1);
            fprintf(external_declarations,
                    "struct __vo4_shadow_%s { const %s *data; size_t length; };\n"
                    "typedef char __vo4_check_%s[(sizeof(struct %s) == sizeof(struct __vo4_shadow_%s) &&\n"
                    "    _Alignof(struct %s) == _Alignof(struct __vo4_shadow_%s) &&\n"
                    "    offsetof(struct %s, data) == 0 &&\n"
                    "    offsetof(struct %s, length) == offsetof(struct __vo4_shadow_%s, length) &&\n"
                    "    __builtin_types_compatible_p(__typeof__(&((struct %s *)0)->data), const %s **) &&\n"
                    "    __builtin_types_compatible_p(__typeof__(&((struct %s *)0)->length), size_t *)) ? 1 : -1];\n",
                    tag, element, tag, tag, tag, tag, tag, tag, tag, tag, tag, element, tag);
        }
        for (StructType *structure = vo4_context->structs; structure; structure = structure->next) {
            if (!structure->native_struct || structure->native_opaque)
                continue;
            const char *tag = structure->name.text;
            fprintf(external_declarations, "struct __vo4_shadow_%s {\n", tag);
            for (Binding *field = structure->fields; field; field = field->next)
                fprintf(external_declarations, "    %s %s;\n", native_struct_field_type(field),
                        field->native_field_name);
            fprintf(external_declarations,
                    "};\nstruct __vo4_align_native_%s { char c; struct %s value; };\n"
                    "struct __vo4_align_shadow_%s { char c; struct __vo4_shadow_%s value; };\n"
                    "typedef char __vo4_size_%s[(sizeof(struct %s) == sizeof(struct __vo4_shadow_%s)) ? 1 : -1];\n"
                    "typedef char __vo4_align_%s[(offsetof(struct __vo4_align_native_%s, value) == "
                    "offsetof(struct __vo4_align_shadow_%s, value)) ? 1 : -1];\n",
                    tag, tag, tag, tag, tag, tag, tag, tag, tag, tag);
            unsigned index = 0;
            for (Binding *field = structure->fields; field; field = field->next, ++index) {
                fprintf(external_declarations,
                        "typedef char __vo4_offset_%s_%u[(offsetof(struct %s, %s) == "
                        "offsetof(struct __vo4_shadow_%s, %s)) ? 1 : -1];\n",
                        tag, index, tag, field->native_field_name, tag, field->native_field_name);
                fprintf(external_declarations,
                        "typedef char __vo4_type_%s_%u[__builtin_types_compatible_p("
                        "__typeof__(((struct %s *)0)->%s), %s) ? 1 : -1];\n",
                        tag, index, tag, field->native_field_name,
                        native_struct_field_type(field));
            }
            fprintf(external_declarations, "static void __vo4_fields_%s(void) {\n", tag);
            index = 0;
            for (Binding *field = structure->fields; field; field = field->next, ++index)
                fprintf(external_declarations, "    %s *p%u = &((struct %s *)0)->%s; (void)p%u;\n",
                        native_struct_field_type(field),
                        index, tag, field->native_field_name, index);
            fputs("}\n", external_declarations);
        }
        fputs("#endif\n", external_declarations);
    }
    if (external_declarations && (fflush(external_declarations) || ferror(external_declarations) ||
                                  fflush(external_symbols) || ferror(external_symbols)))
        fail("could not write external declarations");
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    ctx->output = destination;
    int tasks = 0, isolates = 0, channels = 0;
    for (Class *type = vo4_context->classes; type; type = type->next) {
        if (type->task_result) tasks = 1;
        if (type->isolate) isolates = 1;
        if (type->channel_message) channels = 1;
    }
    for (StructType *type = vo4_context->structs; type; type = type->next)
        if (type->endpoint_message) channels = 1;
    if (channels) {
        tasks = isolates = 1;
        fputs("#define VO4_CHANNELS 1\n", destination);
    }
    int stream = ctx->features & USE_STREAM;
    int async_ops = (ctx->features & USE_LIBRARY) || stream || (ctx->features & USE_READINESS) || (ctx->features & USE_CALLBACKS) || (tasks && (ctx->features & USE_TIMER));
    if (async_ops) {
        tasks = isolates = 1;
        fputs("#define VO4_ASYNC_OPERATIONS 1\n", destination);
        if ((ctx->features & USE_CALLBACKS))
            fputs("#define VO4_RETAINED_CALLBACKS 1\n", destination);
        if ((ctx->features & USE_LIBRARY))
            fputs("#define VO4_ASYNC_LIBRARY 1\n", destination);
        if (stream)
            fputs("#define VO4_ASYNC_STREAM 1\n", destination);
        if (ctx->features & USE_READINESS)
            fputs("#define VO4_READINESS 1\n#if defined(_WIN32) && !defined(WIN32_LEAN_AND_MEAN)\n#define WIN32_LEAN_AND_MEAN 1\n"
                  "#elif defined(__linux__) && !defined(_GNU_SOURCE)\n#define _GNU_SOURCE 1\n#endif\n", destination);
    }
    if (isolates)
        fputs("#define VO4_ISOLATES 1\n", destination);
    fputs("#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)\n#define _DARWIN_C_SOURCE 1\n#endif\n", destination);
    if (tasks) {
        if (library_header)
            fail("tasks require an executable scheduler");
        fputs("#define VO4_TASKS 1\n#define VO4_INTERNAL_COROUTINE_STATE 1\n"
              "#ifndef _DEFAULT_SOURCE\n#define _DEFAULT_SOURCE 1\n#endif\n", destination);
    }
    fputs("#ifdef VO4_IOS_APP\n#define main vo4_program_main\n#endif\n", ctx->output);
    if (isolates)
        fputs(vo4_isolate_heap, destination);
    if (ctx->features & USE_READINESS) fputs(vo4_readiness_api, ctx->output);
    emit_c_runtime_prefix(ctx->output, late_source, ctx->features);
    emit_native_transfer_literal_checks(ctx->output, 0);
    fputs("#ifdef VO4_LIBRARY_RUNTIME\n#define VO4_INTERNAL static\n"
          "#else\n#define VO4_INTERNAL\n#endif\n", ctx->output);
    for (StructType *structure = vo4_context->struct_layouts; structure; structure = structure->layout_next)
        if (structure->enum_type)
            emit_c_enum_type(ctx->output, structure);
    for (Type type = NULL_INTEGER; type <= NULL_TEXT; type++) {
        Type base = base_value_type(type);
        const char *base_c = emit_c_type(base);
        const char *nullable_c = emit_c_type(type);
        fprintf(ctx->output, "typedef struct { uint8_t present; %s value; } %s;\n",
                base_c, nullable_c);
    }
    fprintf(ctx->output, "typedef struct { uint8_t present; uint32_t value; } %s;\n\n",
            emit_c_type(NULL_CHAR4));
    fputc('\n', ctx->output);
    emit_c_runtime_after_types(ctx->output, ctx->features);
    if (tasks)
        fputs(vo4_task_runtime, ctx->output);
    if (channels)
        fputs(vo4_channel_types, ctx->output);
    if (has_native_structs)
        fputs("/* VO4_NATIVE_HEADER_INCLUDES */\n#ifndef VO4_NATIVE_HEADERS_INCLUDED\n"
              "#error C struct headers must be supplied by the Vo4 driver\n#endif\n", ctx->output);
    emit_native_string_arrays(ctx->output, string_vectors, string_depth);
    for (StructType *structure = vo4_context->struct_layouts; structure; structure = structure->layout_next) {
        emit_c_struct(ctx->output, structure);
        if (structure->exception_type)
            emit_c_exception_type(ctx->output, structure);
    }
    /* Managed results need their generated layout before the package bridge. */
    for (MapType *type = vo4_context->map_types; type; type = type->next)
        emit_c_map_type(ctx->output, &ctx->temporary_id, type);
    emit_c_struct_collection_copies(ctx->output);
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next)
        emit_c_class(ctx->output, class_type);
    emit_c_class_copies(ctx->output);
    emit_c_interface_casts(ctx->output, ctx->interface_casts);
    emit_c_static_declarations(ctx);
    if (isolates) {
        fputs(vo4_isolate_runtime, ctx->output);
        fputs(vo4_async_operation_runtime, ctx->output);
        /* Native probes can enable callbacks independently of Vo4 declarations. */
        fputs(vo4_retained_callback_runtime, ctx->output);
        if (ctx->features & USE_READINESS) {
            fputs("static const Vo4ReadyProvider *const vo_providers[] = {\n", ctx->output);
            for (Module *m = first_module(); m; m = m->next)
                if (m->native_used && m->ready_provider)
                    fprintf(ctx->output, "    &%s,\n", m->ready_provider);
            fputs("    NULL\n};\n", ctx->output);
            fputs(vo4_readiness_runtime, ctx->output);
        }
        if (stream)
            fputs(vo4_async_stream_runtime, ctx->output);
        if ((ctx->features & USE_LIBRARY))
            fputs(vo4_async_library_runtime, ctx->output);
        fputs(vo4_isolate_scheduler, ctx->output);
    }
    if (channels)
        fputs(vo4_channel_runtime, ctx->output);
    fputs(tasks ? "#define VO4_ENTRY vo_task_main\n" : "#define VO4_ENTRY main\n", ctx->output);
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!function->reachable || function->abstract_method)
            continue;
        if (emit_c_has_call_site(function)) {
            emit_c_site_signature(ctx->output, function);
            fputs(";\n", ctx->output);
        }
        emit_c_signature(ctx->output, function);
        fputs(";\n", ctx->output);
    }
    for (Function *function = vo4_context->functions; function; function = function->next) {
        if (!function->reachable) continue;
        if (function->native_async_thunk) {
            fprintf(ctx->output, "static int64_t vo_async_thunk_%d(VoLibraryJob *job, uint8_t *data) "
                    "{ return %s(data, job->length", function->native_async_thunk, emit_c_function_name(function));
            unsigned i = 0;
            for (Binding *p = function->parameters->next->next; p; p = p->next) {
                if (p->native_pointer == 2) {
                    fputs(", data + job->length, job->error_size", ctx->output);
                    p = p->next;
                } else if (p->type == NATIVE_PTR && !p->native_pointer) {
                    fputs(", &job->poll", ctx->output);
                } else {
                    fprintf(ctx->output, ", job->leases[%u].handle", i++);
                }
            }
            fputs("); }\n", ctx->output);
        }
        if (!function->native_release_thunk)
            continue;
        Binding *parameter = function->parameters;
        if (parameter->native_release_nonzero)
            fputs("#if INT_MAX > INT64_MAX || INT_MIN < INT64_MIN\n"
                  "#error C int must fit in int64_t for native release status\n"
                  "#endif\n", ctx->output);
        StructType *structure = struct_for_type(parameter->type);
        const char *type = structure ? emit_c_format("struct %s", structure->name.text) :
                           parameter->type == BOOL ? "_Bool" : emit_c_type(parameter->type);
        if (parameter->native_release_nonzero && !parameter->native_pointer)
            fprintf(ctx->output, "static int64_t vo_native_release_thunk_%d(void *handle) { return (int64_t)%s(handle); }\n",
                    function->native_release_thunk, emit_c_function_name(function));
        else
            fprintf(ctx->output, "static %s vo_native_release_thunk_%d(void *handle) { %s%s((%s%s *)handle); }\n",
                    parameter->native_release_nonzero ? "int64_t" : "void",
                    function->native_release_thunk, parameter->native_release_nonzero ? "return (int64_t)" : "",
                    emit_c_function_name(function), parameter->native_pointer == 1 ? "const " : "", type);
    }
    for (StructType *structure = vo4_context->structs; structure; structure = structure->next) {
        if (structure->constructor && structure->constructor->reachable) {
            emit_c_signature(ctx->output, structure->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            if (!method->reachable || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = vo4_context->classes; class_type; class_type = class_type->next) {
        if (class_type->constructor && class_type->constructor->reachable) {
            emit_c_signature(ctx->output, class_type->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (!method->reachable || method->abstract_method || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
            if (method->task_body) {
                const char *name = emit_c_function_name(method);
                fprintf(ctx->output, "static void %s_task(VoObject *env, void *out) {\n    ", name);
                if (method->type != VOID)
                    fprintf(ctx->output, "*(%s *)out = ", emit_c_type(method->type));
                fprintf(ctx->output, "%s(env);\n}\n", name);
            }
        }
    }
    fputc('\n', ctx->output);
    for (EmitBody *b = ctx->bodies; b != functions_start; b = b->next)
        if (b->function->reachable) copy_range(bodies, destination, b->begin, b->end);
    /* Bound method wrappers can call virtual dispatchers. */
    emit_c_callable_wrappers(ctx->output, ctx->callable_wrappers);
    long start = 0;
    for (EmitBody *b = functions_start; b; b = b->next)
        if (!b->function->reachable) {
            copy_range(bodies, destination, start, b->begin);
            start = b->end;
        }
    copy_range(bodies, destination, start, body_size);
    if (tasks) {
        fputs("static void vo_main_body(VoObject *env, void *out) { *(int *)out = vo_task_main(); }\n", destination);
        fputs("#ifdef VO4_PROCESS_ARGV\n"
                  "int main(int argc, char **argv) {\n"
                  "    vo_process_init(argc, argv);\n"
                  "#else\nint main(void) {\n#endif\n", destination);
        fputs("    return vo_task_schedule(vo_main_body);\n}\n", destination);
    }
    emit_ios_application_callbacks(ctx->output);
    emit_library_exports(ctx->output, library_header);
    if (isolates)
        fputs("#pragma pop_macro(\"free\")\n#pragma pop_macro(\"calloc\")\n#pragma pop_macro(\"malloc\")\n", destination);

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
}
