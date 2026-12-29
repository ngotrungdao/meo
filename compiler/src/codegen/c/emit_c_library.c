#include "core/compiler_internal.h"
#include "emit_c_library.h"
#include "../../../../driver/common/source_build.h"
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
#include "../../../../runtime/concurrency/task_runtime.h"
#include "../../../../runtime/concurrency/isolate_runtime.h"
#include "../../../../runtime/async/async_operation_runtime.h"
#include "../../../../runtime/concurrency/retained_callback_runtime.h"
#include "../../../../runtime/async/async_stream_runtime.h"
#include "../../../../runtime/async/async_library_runtime.h"
#include "../../../../runtime/async/readiness_runtime.h"
#include "../../../../runtime/concurrency/channel_runtime.h"
#include <string.h>
int library_export(Function *function) {
    return function->c_export &&
           (!meo_context->entry_module || !meo_context->entry_module->package ||
            (function->name.unit && function->name.unit->package == meo_context->entry_module->package));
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
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function))
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_nested_array(parameter))
                    return 1;
    return 0;
}

static int library_struct_is_public(StructType *wanted);

static int library_abi_version(void) {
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

static int library_has_string_array(void) {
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

static void library_output_overlap_check(FILE *output, const char *left, const char *right) {
    fprintf(output, "    if ((uintptr_t)%s <= (uintptr_t)%s ?\n"
                    "        (uintptr_t)%s - (uintptr_t)%s < sizeof(*%s) :\n"
                    "        (uintptr_t)%s - (uintptr_t)%s < sizeof(*%s))\n"
                    "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
            left, right, right, left, left, left, right, right);
}

static const char *library_scalar_type(Type type, int header) {
    return type == BOOL ? (header ? "meo_bool" : "_Bool") : emit_c_type(type);
}

static const char *library_prefix(void);
static const char *library_struct_type(StructType *structure);
static const char *library_array_element_c_type(Type type, int header);

static const char *library_nested_row_type_name(int header) {
    (void)header;
    return emit_c_format("%slist_int32_view", library_prefix());
}

static const char *library_nested_array_helper_name(void) {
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

static void emit_collection_output(FILE *output, Binding *parameter, int header);

static void emit_library_array_types(FILE *output, int header) {
    int nested_rows_emitted = 0;
    for (Function *function = meo_context->functions; function; function = function->next) {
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
    for (Function *function = meo_context->functions; function; function = function->next) {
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

/* Header typedef spellings are public.  Only the image's translation unit
   shares C's ordinary identifier namespace with native declarations. */
static const char *library_image_struct_type(StructType *structure) {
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

static const char *library_struct_helper(StructType *structure, const char *suffix) {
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

static const char *library_legacy_struct_type(StructType *structure) {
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

static const char *library_array_element_c_type(Type type, int header) {
    if (has_nullable_storage(type))
        return emit_c_format("meo_n%s%s", library_prefix() + strlen("meo_p"),
                             collection_leaf_name(base_value_type(type)));
    StructType *structure = struct_for_type(type);
    if (type == TEXT)
        return header ? "meo_string_view" : "MeoLibraryStringView";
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
    for (StructType *structure = meo_context->struct_layouts; structure; structure = structure->layout_next) {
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
    for (StructType *structure = meo_context->struct_layouts; structure; structure = structure->layout_next) {
        if (structure->managed || !library_struct_is_public(structure))
            continue;
        const char *legacy = library_legacy_struct_type(structure);
        if (legacy)
            fprintf(output, "typedef %s %s;\n",
                    header ? library_struct_type(structure) : library_image_struct_type(structure), legacy);
    }
    if (header)
        return;
    for (StructType *structure = meo_context->struct_layouts; structure; structure = structure->layout_next) {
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
                fprintf(output, "    if (!meo_char4_valid(value.%s)) return 0;\n",
                        field->name);
            else if (field->type == NULL_CHAR4)
                fprintf(output, "    if (value.%s.present && !meo_char4_valid(value.%s.value)) return 0;\n",
                        field->name, field->name);
        }
        fputs("    return 1;\n}\n", output);
    }
    fputc('\n', output);
}

static const char *library_prefix(void) {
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

static const char *library_ranges_overlap_name(void) {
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

const char *native_struct_field_type(Binding *field) {
    StructType *nested = struct_for_type(field->native_field_type);
    if (nested && nested->native_struct)
        return emit_c_native_record(nested);
    return field->native_field_type == BOOL ? "_Bool" : emit_c_type(field->native_field_type);
}

void emit_native_transfer_literal_checks(FILE *output, int guard) {
    unsigned index = 0;
    for (Function *function = meo_context->functions; function; function = function->next)
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
            int transfer_literal = parameter->native_take_policy == 8 ||
                                   parameter->native_take_policy == 9;
            int output_literal = parameter->native_owned_out_conditional &&
                                 (parameter->native_owned_out_policy == 8 ||
                                  parameter->native_owned_out_policy == 9);
            if (!function->external || (!transfer_literal && !output_literal))
                continue;
            if (!index && guard)
                fputs("#ifndef MEO_NATIVE_TRANSFER_LITERAL_CHECKS\n"
                      "#define MEO_NATIVE_TRANSFER_LITERAL_CHECKS 1\n", output);
            const char *type = emit_c_type(function->external_result);
            const char *literal = emit_c_native_transfer_literal(parameter);
            if (parameter->native_take_negative)
                fprintf(output, "typedef char meo_native_transfer_literal_out_of_range_%u"
                        "[(((%s)-1 < (%s)0) && ((intmax_t)(%s)%s == %s)) ? 1 : -1];\n",
                        ++index, type, type, type, literal, literal);
            else
                fprintf(output, "typedef char meo_native_transfer_literal_out_of_range_%u"
                        "[(((%s)%s >= (%s)0) && ((uintmax_t)(%s)%s == %s)) ? 1 : -1];\n",
                        ++index, type, literal, type, type, literal, literal);
        }
    if (index && guard)
        fputs("#endif\n", output);
}

/* Keep input-only types out of the export symbol namespace. */
static const char *input_name(Function *function, unsigned index, unsigned depth) {
    return emit_c_format("meo_i%s%u_%u_%s", library_prefix() + strlen("meo_p"),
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
        fprintf(out, "        { MeoLibraryStringView s = %s; size_t bad;\n"
                     "          if ((!s.data && s.length) || s.length > INT64_MAX || s.length == SIZE_MAX ||\n"
                     "              s.length > UINTPTR_MAX - (uintptr_t)s.data || s.length > SIZE_MAX - *bytes ||\n"
                     "              !meo_string_valid_utf8((MeoString){(const char *)s.data, s.length, 0}, &bad)) return 0;\n"
                     "          *bytes += s.length; }\n", value);
    } else if (type == CHAR4)
        fprintf(out, "        if (!meo_char4_valid(%s)) return 0;\n", value);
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
        fprintf(out, "        MeoOwner %s; meo_track_text(&%s, &%s);\n", guard, guard, slot);
    else if (emit_c_managed_struct(type))
        fprintf(out, "        MeoOwner %s; meo_track_value(&%s, &%s, %s, NULL);\n",
                guard, guard, slot, emit_c_struct_helper(type, "meo_struct_drop_"));
    if (optional) {
        fprintf(out, "        if (%s.present) {\n", source);
        source = emit_c_format("%s.value", source);
    }
    if (type == TEXT)
        fprintf(out, "        meo_string_append(&%s, (MeoString){(const char *)%s.data, %s.length, 0});\n",
                slot, source, source);
    else if (emit_c_managed_struct(type))
        fprintf(out, "        if (!%s(&%s, %s)) { meo_cleanup_to(owner); return 0; }\n",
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
        fprintf(out, "        { MeoString s = %s; size_t bad;\n"
                     "          if (s.length > INT64_MAX || s.length > limit - *used ||\n"
                     "              (s.length && (!s.bytes || !meo_string_valid_utf8(s, &bad)))) return 0;\n"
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
                structure ? library_struct_helper(structure, "valid") : "meo_char4_valid", source);
    fprintf(out, "        if (base) %s = %s;\n", target, source);
}

/* Run the same walk first to measure, then to populate a single aligned block. */
void emit_pack_level(FILE *out, int tag, const char *name, const char *item,
                            const char *next) {
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    int pair = map && map->value != VOID;
    const char *container = map ? "MeoValueMap" : "MeoEmbeddedList";
    fprintf(out, "static int %s_pack(MeoObject *object, unsigned char *base, size_t limit,\n"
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
        fprintf(out, "        %s *entry = (%s *)meo_map_ordered(src)[i];\n", entry, entry);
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
        emit_packed_value(out, type, emit_c_format("*(const %s *)meo_list_stored_at(src, i)",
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
    fprintf(out, "static int %s_ranges(MeoCopyPlan *plan, %s *data, size_t count) {\n"
                 "    int status = meo_copy_range(plan, data, count * sizeof(*data));\n", name, item);
    if (next)
        fprintf(out, "    for (size_t i = 0; !status && i < count; ++i)\n"
                     "        status = %s_ranges(plan, %s.data, %s.length);\n", next, slot, slot);
    const char *container = map ? "MeoValueMap" : "MeoEmbeddedList";
    fprintf(out, "    return status;\n}\n"
                 "static int %s_stage(MeoCopyPlan *plan, MeoObject *object, %s *data, size_t count) {\n"
                 "    %s *src = (%s *)object;\n"
                 "    if (!src || src->count != count) return 0;\n"
                 "    if (!count) return 1;\n", name, item, container, container);
    if (!next)
        fprintf(out, "    %s *items = meo_copy_stage(plan, data, count * sizeof(*data));\n"
                     "    if (!items) return 0;\n"
                     "    unsigned char *base = (unsigned char *)items;\n", item);
    fputs("    for (size_t i = 0; i < count; ++i) {\n", out);
    if (map) {
        const char *entry = emit_c_map_entry_type(map);
        fprintf(out, "        %s *entry = (%s *)meo_map_ordered(src)[i];\n", entry, entry);
        if (pair) {
            fprintf(out, "        %s key = {0};\n", emit_c_type(map->key));
            emit_input_value(out, map->key, "key", "data[i].key", NULL);
            fputs("        if (meo_map_at(src, &key) != &entry->header) return 0;\n", out);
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
        emit_packed_value(out, type, emit_c_format("*(const %s *)meo_list_stored_at(src, i)",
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

    fprintf(out, "static int %s_copy(MeoOwner *owner, const %s *data, size_t count) {\n", name, item);
    if (map)
        fprintf(out, "    MeoValueMap *dst = meo_map_new_owner(owner, &meo_map_type_%d);\n", -tag);
    else if (child)
        fprintf(out, "    MeoEmbeddedList *dst = meo_list_new_owner(owner, &%s_type);\n",
                emit_c_child_symbol(NULL, tag));
    else
        fprintf(out, "    MeoEmbeddedList *dst = meo_list_new_stored(owner, %s);\n",
                emit_c_lowering_list_storage_arguments(tag));
    fputs("    for (size_t i = 0; i < count; ++i) {\n", out);
    if (map) {
        fprintf(out, "        %s entry = {0};\n", emit_c_map_entry_type(map));
        emit_input_value(out, map->key, "entry.key", pair ? "data[i].key" : "data[i]", "key_guard");
        fputs("        if (meo_map_at(dst, &entry.key)) { meo_cleanup_to(owner); return 0; }\n", out);
    }
    if (child) {
        fprintf(out, "        MeoOwner nested;\n"
                     "        if (!%s_copy(&nested, %s.data, %s.length)) { meo_cleanup_to(owner); return 0; }\n",
                next, source, source);
        if (map)
            fputs("        meo_map_require(meo_map_put_embedded(dst, &entry.key, &entry.header, &nested, 0));\n", out);
        else
            fputs("        meo_require_list(meo_list_append_prepared(dst, NULL, nested.object));\n"
                  "        meo_disarm_owner(&nested);\n", out);
    } else if (map) {
        if (pair)
            emit_input_value(out, value, "entry.value", source, "value_guard");
        fputs("        meo_map_require(meo_map_put(dst, &entry.key, &entry.header, 1));\n", out);
        if (emit_c_managed_value(value))
            fputs("        meo_disarm_owner(&value_guard);\n", out);
    } else {
        fprintf(out, "        %s element = {0};\n", emit_c_type(value));
        emit_input_value(out, value, "element", source, "value_guard");
        fputs("        meo_require_list(meo_list_add_stored(dst, &element));\n", out);
        if (emit_c_managed_value(value))
            fputs("        meo_disarm_owner(&value_guard);\n", out);
    }
    if (map && emit_c_managed_value(map->key))
        fputs("        meo_disarm_owner(&key_guard);\n", out);
    fputs("    }\n    return 1;\n}\n", out);
}

static const char *output_prefix_for(Binding *parameter) {
    return emit_c_format("meo_o%s%s", library_prefix() + strlen("meo_p"),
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
    for (Function *function = meo_context->functions; function; function = function->next) {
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
    for (Function *f = meo_context->functions; f; f = f->next)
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
                         "        MeoOwner child;\n"
                         "        if (!%s_0_copy(&child, %s.data, %s.length)) { meo_release_owner(); return 0; }\n"
                         "        %s = child.object; meo_disarm_owner(&child);\n"
                         "    }\n", src, managed_field_prefix(s, f), src, src, dst);
        else if (f->type == TEXT)
            fprintf(out, "    meo_string_append(&%s, (MeoString){(const char *)%s.data, %s.length, 0});\n",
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
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next)
        if (s->managed && s->library_depth > max_depth)
            max_depth = s->library_depth;
    for (int depth = 1; depth <= max_depth; ++depth)
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next) {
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
        for (Function *f = meo_context->functions; f; f = f->next)
            if ((library_export(f) && equal(emit_c_format("%s%s", library_prefix(), f->name.text), release)) ||
                (f->external && (equal(native_symbol(f), release) || equal(native_symbol(f), owned)))) {
                locate(f->name);
                fail("function declaration conflicts with a managed struct result or release");
            }
        fprintf(out, "typedef struct %s { const %s *data; uint64_t _token; } %s;\n", owned, view, owned);
        if (header)
            fprintf(out, "meo_status %s(meo_context *context, %s *result);\n", release, owned);
    }
}

static void emit_copyback_preflight(FILE *out, Function *function) {
    fputs("    MeoCopyPlan *plan = &call_state->plan;\n", out);
    if (function->type != VOID)
        fputs("    status = meo_copy_range(plan, result, sizeof(*result));\n", out);
    unsigned index = 0;
    for (Binding *p = function->parameters; p; p = p->next, ++index) {
        if (library_collection_copyback(p))
            fprintf(out, "    if (!status) status = %s_ranges(plan, argument_%u, argument_%u_length);\n",
                    input_name(function, index, 0), index, index);
        else if (library_array_copyback(p))
            fprintf(out, "    if (!status) status = meo_copy_range(plan, argument_%u, argument_%u_length * sizeof(*argument_%u));\n",
                    index, index, index);
        else if (library_array_output(p) || library_buffer_parameter(p))
            fprintf(out, "    if (!status) status = meo_copy_range(plan, argument_%u_result, sizeof(*argument_%u_result));\n",
                    index, index);
        else if (p->library_struct_pointer == 2)
            fprintf(out, "    if (!status) status = meo_copy_range(plan, argument_%u, sizeof(*argument_%u));\n",
                    index, index);
    }
    fputs("    if (!status) status = meo_copy_validate(plan);\n"
          "    if (status) goto input_rejected;\n", out);
}

void emit_c_library_exports(FILE *output, FILE *header) {
    const char *prefix = library_prefix();
    if (header) {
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
        fputs("#include <stdint.h>\n#include <stddef.h>\n"
              "#if defined(MEO_ABI_VERSION_MAJOR) && MEO_ABI_VERSION_MAJOR != 2\n"
              "#error Incompatible Meo C ABI headers\n"
              "#endif\n"
              "#ifndef MEO_ABI_VERSION_MAJOR\n"
              "#define MEO_ABI_VERSION_MAJOR 2\n"
              "#endif\n"
              "#ifndef MEO_C_ABI_COMPAT_DEFINED\n"
              "#define MEO_C_ABI_COMPAT_DEFINED\n"
              "static inline int meo_abi_compatible(uint32_t actual, uint32_t required) {\n"
              "    return (actual >> 16) == (required >> 16) && (actual & 0xffffu) >= (required & 0xffffu);\n"
              "}\n"
              "#endif\n"
              "#ifndef MEO_C_ABI_TYPES_DEFINED\n"
              "#define MEO_C_ABI_TYPES_DEFINED\n"
              "typedef struct MeoLibraryContext meo_context;\n"
              "typedef int32_t meo_status;\n"
              "#ifdef __cplusplus\n"
              "typedef bool meo_bool;\n"
              "#else\n"
              "typedef _Bool meo_bool;\n"
              "#endif\n"
              "typedef struct { unsigned char *data; size_t length; } meo_buffer;\n"
              "typedef struct { const char *name, *path; int32_t line; } meo_error;\n"
              "enum { MEO_OK, MEO_INVALID_ARGUMENT, MEO_BUSY, MEO_REENTRANT,\n"
              "       MEO_FAILED, MEO_PLATFORM_ERROR, MEO_EXCEPTION, MEO_FATAL, MEO_BUFFER_TOO_SMALL };\n"
              "#endif\n"
              "#ifdef __cplusplus\nextern \"C\" {\n#endif\n", header);
        if (library_has_string_array())
            fputs("#ifndef MEO_C_STRING_VIEW_DEFINED\n#define MEO_C_STRING_VIEW_DEFINED\n"
                  "typedef struct { const unsigned char *data; size_t length; } meo_string_view;\n"
                  "#endif\n", header);
        fprintf(header, "#define %sABI_VERSION UINT32_C(0x%08x)\n"
                        "uint32_t %sabi_version(void);\n"
                        "meo_status %scontext_create(meo_context **result);\n"
                        "meo_status %scontext_destroy(meo_context *context);\n"
                        "meo_status %slast_error(meo_context *context, meo_error *result);\n"
                        "meo_status %slast_error_message(meo_context *context, char *buffer, size_t capacity, size_t *required);\n"
                        "meo_status %sbuffer_release(meo_buffer *buffer);\n",
                        prefix, library_abi_version(),
                        prefix, prefix, prefix, prefix, prefix, prefix);
        emit_library_struct_declarations(header, 1);
        emit_managed_views(header, 1);
        emit_library_array_types(header, 1);
        emit_collection_inputs(header, 1);
        for (Function *function = meo_context->functions; function; function = function->next)
            if (library_export(function))
                for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                    if (library_array_output(parameter) &&
                        library_first_array_output(function, parameter))
                        fprintf(header, "meo_status %s(meo_context *context, %s *array);\n",
                                library_array_release_name_for(parameter, 1),
                                library_array_type_name_for(parameter, 1));
        for (Function *function = meo_context->functions; function; function = function->next) {
            if (!library_export(function))
                continue;
            fprintf(header, "meo_status %s%s(meo_context *context", prefix, function->name.text);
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
                    fprintf(header, ", const unsigned char *argument_%u, size_t argument_%u_length, meo_buffer *argument_%u_result",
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
                fprintf(header, ", %s *result", function->type == TEXT ? "meo_buffer" :
                        structure && structure->managed ? managed_result_type(structure) :
                        structure ? library_struct_type(structure) : library_scalar_type(function->type, 1));
            }
            fputs(");\n", header);
        }
        fputs("#ifdef __cplusplus\n}\n#endif\n", header);
        if (fflush(header) || ferror(header))
            fail("could not write C library header");
    }
    fputs("#ifdef MEO_LIBRARY_RUNTIME\n"
          "#ifdef _WIN32\n"
          "#define MEO_LIBRARY_EXPORT __declspec(dllexport)\n"
          "#else\n"
          "#define MEO_LIBRARY_EXPORT __attribute__((visibility(\"default\")))\n"
          "#endif\n", output);
    fprintf(output, "MEO_LIBRARY_EXPORT uint32_t %sabi_version(void) {\n"
          "    return UINT32_C(0x%08x);\n"
          "}\n"
          "MEO_LIBRARY_EXPORT int32_t %scontext_create(MeoLibraryContext **result) {\n"
          "    return meo_library_context_create(result);\n"
          "}\n"
          "MEO_LIBRARY_EXPORT int32_t %scontext_destroy(MeoLibraryContext *context) {\n"
          "    return meo_library_context_destroy(context);\n"
          "}\n"
          "MEO_LIBRARY_EXPORT int32_t %slast_error(MeoLibraryContext *context, MeoLibraryError *result) {\n"
          "    return meo_library_last_error(context, result);\n"
          "}\n"
          "MEO_LIBRARY_EXPORT int32_t %slast_error_message(MeoLibraryContext *context, char *buffer, size_t capacity, size_t *required) {\n"
          "    return meo_library_last_error_message(context, buffer, capacity, required);\n"
          "}\n"
          "MEO_LIBRARY_EXPORT int32_t %sbuffer_release(MeoLibraryBuffer *buffer) {\n"
          "    return meo_library_buffer_release(buffer);\n"
          "}\n",           prefix, library_abi_version(),
          prefix, prefix, prefix, prefix, prefix);
    emit_library_struct_declarations(output, 0);
    if (library_has_string_array())
        fputs("typedef struct { const unsigned char *data; size_t length; } MeoLibraryStringView;\n"
              "static int meo_library_string_array_copy(MeoEmbeddedList *list, void **result) {\n"
              "    size_t count = list->count, total, bad;\n"
              "    if (count > SIZE_MAX / sizeof(MeoLibraryStringView)) return MEO_LIBRARY_FAILED;\n"
              "    total = count * sizeof(MeoLibraryStringView);\n"
              "    for (size_t i = 0; i < count; ++i) {\n"
              "        MeoString s = *(MeoString *)meo_list_stored_at(list, i);\n"
              "        if (!meo_string_valid_utf8(s, &bad) || s.length > SIZE_MAX - total)\n"
              "            return MEO_LIBRARY_FAILED;\n"
              "        total += s.length;\n"
              "    }\n"
              "    if (!total) { *result = NULL; return MEO_LIBRARY_OK; }\n"
              "    MeoLibraryStringView *copy = malloc(total);\n"
              "    if (!copy) return MEO_LIBRARY_FAILED;\n"
              "    unsigned char *bytes = (unsigned char *)(copy + count);\n"
              "    for (size_t i = 0; i < count; ++i) {\n"
              "        MeoString s = *(MeoString *)meo_list_stored_at(list, i);\n"
              "        copy[i] = (MeoLibraryStringView){s.length ? bytes : NULL, s.length};\n"
              "        if (s.length) { memcpy(bytes, s.bytes, s.length); bytes += s.length; }\n"
              "    }\n"
              "    *result = copy; return MEO_LIBRARY_OK;\n"
              "}\n", output);
    emit_managed_views(output, 0);
    emit_library_array_types(output, 0);
    emit_collection_inputs(output, 0);
    if (library_has_nested_array())
        fprintf(output,
                "static int %s(MeoEmbeddedList *list, void **result) {\n"
                "    if (!list || !result) return MEO_LIBRARY_FAILED;\n"
                "    size_t rows_count = list->count, value_count = 0, total_bytes;\n"
                "    if (rows_count > INT64_MAX || rows_count > SIZE_MAX / sizeof(%s)) return MEO_LIBRARY_FAILED;\n"
                "    size_t rows_bytes = rows_count * sizeof(%s);\n"
                "    for (size_t i = 0; i < rows_count; ++i) {\n"
                "        MeoEmbeddedList *row = (MeoEmbeddedList *)list->items[i];\n"
                "        int64_t count = row ? meo_list_count(row) : -1;\n"
                "        if (count < 0 || (uint64_t)count > SIZE_MAX / sizeof(int32_t) ||\n"
                "            (uint64_t)count > SIZE_MAX - value_count ||\n"
                "            value_count + (size_t)count > SIZE_MAX / sizeof(int32_t) ||\n"
                "            value_count + (size_t)count > INT64_MAX)\n"
                "            return MEO_LIBRARY_FAILED;\n"
                "        value_count += (size_t)count;\n"
                "    }\n"
                "    size_t values_bytes = value_count * sizeof(int32_t);\n"
                "    if (rows_bytes > SIZE_MAX - values_bytes) return MEO_LIBRARY_FAILED;\n"
                "    total_bytes = rows_bytes + values_bytes;\n"
                "    if (!total_bytes) { *result = NULL; return MEO_LIBRARY_OK; }\n"
                "    %s *rows = malloc(total_bytes);\n"
                "    if (!rows) return MEO_LIBRARY_FAILED;\n"
                "    int32_t *values = value_count ? (int32_t *)(rows + rows_count) : NULL;\n"
                "    size_t offset = 0;\n"
                "    for (size_t i = 0; i < rows_count; ++i) {\n"
                "        MeoEmbeddedList *row = (MeoEmbeddedList *)list->items[i];\n"
                "        size_t count = row->count;\n"
                "        rows[i].data = count ? values + offset : NULL;\n"
                "        rows[i].length = count;\n"
                "        for (size_t j = 0; j < count; ++j)\n"
                "            values[offset++] = *(const int32_t *)meo_list_stored_at(row, j);\n"
                "    }\n"
                "    *result = rows;\n"
                "    return MEO_LIBRARY_OK;\n"
                "}\n",
                library_nested_array_helper_name(), library_nested_row_type_name(0),
                library_nested_row_type_name(0), library_nested_row_type_name(0));
    fputs("static int meo_library_array_release_item(MeoLibraryContext *context, void *data,\n"
          "        size_t length, size_t element_size, uint64_t token, int element_type) {\n"
          "    if (!context || context->identity != &meo_library_identity || !token)\n"
          "        return MEO_LIBRARY_INVALID_ARGUMENT;\n"
          "    if (!meo_runtime_thread_ready()) return MEO_LIBRARY_PLATFORM_ERROR;\n"
          "    if (meo_active_runtime != &meo_default_runtime) return MEO_LIBRARY_REENTRANT;\n"
          "    int status = meo_library_lock(context);\n"
          "    if (status != MEO_LIBRARY_OK) return status;\n"
          "    MeoLibraryArray **link = &context->arrays;\n"
          "    while (*link && (*link)->token != token) link = &(*link)->next;\n"
          "    if (!*link || (*link)->data != data || (*link)->length != length ||\n"
          "        (*link)->element_size != element_size || (*link)->element_type != element_type) {\n"
          "        meo_library_unlock(context);\n"
          "        return MEO_LIBRARY_INVALID_ARGUMENT;\n"
          "    }\n"
          "    MeoLibraryArray *owned = *link;\n"
          "    *link = owned->next;\n"
          "    free(owned->data);\n"
          "    free(owned);\n"
          "    meo_library_unlock(context);\n"
          "    return MEO_LIBRARY_OK;\n"
          "}\n", output);
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next)
        if (s->managed && managed_result_exported(s))
            fprintf(output,
                    "MEO_LIBRARY_EXPORT int32_t %s(MeoLibraryContext *context, %s *result) {\n"
                    "    if (!result) return MEO_LIBRARY_INVALID_ARGUMENT;\n"
                    "    int status = meo_library_array_release_item(context, (void *)result->data,\n"
                    "        1, sizeof(*result->data), result->_token, %d);\n"
                    "    if (status == MEO_LIBRARY_OK) *result = (%s){0};\n"
                    "    return status;\n}\n",
                    managed_release_name(s), managed_result_type(s), 0x10000000 + s->type, managed_result_type(s));
    for (Function *function = meo_context->functions; function; function = function->next)
        if (library_export(function))
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                if (library_array_output(parameter) &&
                    library_first_array_output(function, parameter)) {
                    fprintf(output,
                            "MEO_LIBRARY_EXPORT int32_t %s(MeoLibraryContext *context, %s *array) {\n"
                            "    if (!array) return MEO_LIBRARY_INVALID_ARGUMENT;\n"
                            "    int status = meo_library_array_release_item(context, (void *)array->data,\n"
                            "        array->length, array->element_size, array->_token, %d);\n"
                            "    if (status == MEO_LIBRARY_OK) *array = (%s){0};\n"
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
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        StructType *managed = emit_c_managed_struct(function->type) ? struct_for_type(function->type) : NULL;
        fprintf(output, "MEO_LIBRARY_EXPORT int32_t %s%s(MeoLibraryContext *context",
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
                fprintf(output, ", const unsigned char *argument_%u, size_t argument_%u_length, MeoLibraryBuffer *argument_%u_result",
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
            fprintf(output, ", %s *result", function->type == TEXT ? "MeoLibraryBuffer" :
                    managed ? managed_result_type(managed) :
                    structure ? library_image_struct_type(structure) : library_scalar_type(function->type, 0));
        }
        fputs(") {\n", output);
        if (function->type != VOID)
            fputs("    if (!result) return MEO_LIBRARY_INVALID_ARGUMENT;\n", output);
        if (managed)
            fputs("    if (result->data || result->_token) return MEO_LIBRARY_INVALID_ARGUMENT;\n", output);
        const char *state_type = emit_c_format("MeoLibraryState_%s",
                                               emit_c_function_name(function));
        fprintf(output, "    typedef struct %s {\n", state_type);
        int state_fields = 0;
        int copy_plan = library_has_copyback_plan(function);
        if (copy_plan)
            fputs("        MeoCopyPlan plan;\n", output);
        if (managed) {
            fputs("        MeoLibraryArray *managed_result;\n", output);
            state_fields++;
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (library_buffer_parameter(parameter) || parameter->type == TEXT) {
                fprintf(output, "        MeoOwner owner_%u;\n", index);
                state_fields++;
            }
            if (parameter->type == TEXT) {
                fprintf(output, "        MeoString text_%u;\n", index);
                state_fields++;
            }
            if (library_buffer_parameter(parameter)) {
                fprintf(output, "        MeoNativeBuffer *buffer_%u;\n", index);
                state_fields++;
            }
            if (library_array_parameter(parameter)) {
                fprintf(output, "        MeoOwner array_owner_%u, weak_owner_%u;\n"
                                "        MeoEmbeddedList *array_list_%u;\n"
                                "        MeoWeakControl *volatile array_handle_%u;\n"
                                "        void *array_copy_%u;\n",
                        index, index, index, index, index);
                state_fields += 5;
                if (library_array_output(parameter)) {
                    fprintf(output, "        MeoLibraryArray *array_result_entry_%u;\n"
                                    "        void *array_result_data_%u;\n",
                            index, index);
                    state_fields += 2;
                }
            }
        }
        if (function->type == TEXT) {
            fputs("        MeoLibraryBuffer staged_text_result;\n", output);
            state_fields++;
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter)) {
                fprintf(output, "        MeoLibraryBuffer staged_buffer_%u;\n", index);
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
                fprintf(output, "    if (!argument_%u_result) return MEO_LIBRARY_INVALID_ARGUMENT;\n",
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
                                        "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                                library_ranges_overlap_name(), index, index,
                                other_index, other_index, other_index);
                }
            } else if (library_collection_input(parameter)) {
                fprintf(output, "    { size_t bytes = 0;\n"
                                "      if (!%s_valid(argument_%u, argument_%u_length, &bytes)) return MEO_LIBRARY_INVALID_ARGUMENT; }\n",
                        input_name(function, index, 0), index, index);
            } else if (library_array_parameter(parameter)) {
                Type element = library_array_element(parameter);
                fprintf(output, "    if ((!argument_%u && argument_%u_length) ||\n"
                                "        argument_%u_length > INT64_MAX ||\n"
                                "        argument_%u_length > SIZE_MAX / sizeof(*argument_%u) ||\n"
                                "        argument_%u_length > (UINTPTR_MAX - (uintptr_t)argument_%u) / sizeof(*argument_%u))\n"
                                "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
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
                            "            return MEO_LIBRARY_INVALID_ARGUMENT;\n"
                            "        nested_sum_%u += row_length;\n"
                            "    }\n",
                            index,
                            index, index, index, index, index,
                            index, index, index, index,
                            index, index, index, index, index);
                else if (element == CHAR4)
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u)\n"
                                    "        if (!meo_char4_valid(argument_%u[check_%u]))\n"
                                    "            return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index, index, index);
                else if (element == TEXT)
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u) {\n"
                                    "        MeoLibraryStringView s = argument_%u[check_%u]; size_t bad;\n"
                                    "        if ((!s.data && s.length) || s.length == SIZE_MAX ||\n"
                                    "            s.length > UINTPTR_MAX - (uintptr_t)s.data ||\n"
                                    "            (uint64_t)s.length > INT64_MAX ||\n"
                                    "            !meo_string_valid_utf8((MeoString){(const char *)s.data, s.length, 0}, &bad))\n"
                                    "            return MEO_LIBRARY_INVALID_ARGUMENT;\n"
                                    "    }\n",
                            index, index, index, index, index, index);
                else if (struct_for_type(element))
                    fprintf(output, "    for (size_t check_%u = 0; check_%u < argument_%u_length; ++check_%u)\n"
                                    "        if (!%s(argument_%u[check_%u]))\n"
                                    "            return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index,
                            library_struct_helper(struct_for_type(element), "valid"),
                            index, index);
            } else if (library_buffer_parameter(parameter)) {
                fprintf(output, "    if (!argument_%u_result || (!argument_%u && argument_%u_length) ||\n"
                                "        argument_%u_length > INT64_MAX) return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index);
                if (function->type != VOID)
                    fprintf(output, "    if ((uintptr_t)argument_%u_result <= (uintptr_t)result ?\n"
                                    "        (uintptr_t)result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result) :\n"
                                    "        (uintptr_t)argument_%u_result - (uintptr_t)result < sizeof(*result))\n"
                                    "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            index, index, index, index);
                unsigned previous_index = 0;
                for (Binding *previous = function->parameters; previous != parameter; previous = previous->next, ++previous_index)
                    if (library_buffer_parameter(previous))
                        fprintf(output, "    if ((uintptr_t)argument_%u_result <= (uintptr_t)argument_%u_result ?\n"
                                        "        (uintptr_t)argument_%u_result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result) :\n"
                                        "        (uintptr_t)argument_%u_result - (uintptr_t)argument_%u_result < sizeof(*argument_%u_result))\n"
                                        "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                                index, previous_index, previous_index, index, index,
                                index, previous_index, previous_index);
                    else if (library_array_output(previous))
                        library_output_overlap_check(output,
                                emit_c_format("argument_%u_result", index),
                                emit_c_format("argument_%u_result", previous_index));
            } else if (parameter->type == CHAR4)
                fprintf(output, "    if (!meo_char4_valid(argument_%u)) return MEO_LIBRARY_INVALID_ARGUMENT;\n", index);
            else if (struct_for_type(parameter->type)) {
                if (parameter->library_struct_pointer)
                    fprintf(output, "    if (!argument_%u) return MEO_LIBRARY_INVALID_ARGUMENT;\n", index);
                fprintf(output, "    if (!%s(%sargument_%u)) return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                        library_struct_helper(struct_for_type(parameter->type), "valid"),
                        parameter->library_struct_pointer ? "*" : "", index);
            }
            else if (parameter->type == TEXT)
                fprintf(output, "    if (!argument_%u && argument_%u_length) return MEO_LIBRARY_INVALID_ARGUMENT;\n"
                                "    size_t bad_%u;\n"
                                "    if (!meo_string_valid_utf8((MeoString){(const char *)argument_%u, argument_%u_length, 0}, &bad_%u))\n"
                                "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_array_output(parameter))
                fprintf(output, "    if (argument_%u_result->data || argument_%u_result->length ||\n"
                                "        argument_%u_result->element_size || argument_%u_result->_token)\n"
                                "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (copy_plan || !library_array_copyback(parameter))
                continue;
            const char *overlap = library_ranges_overlap_name();
            if (function->type != VOID)
                fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                "                               result, sizeof(*result)))\n"
                                "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                        overlap, index, index, index);
            unsigned other_index = 0;
            for (Binding *other = function->parameters; other; other = other->next, ++other_index) {
                if (other == parameter)
                    continue;
                if (other->library_struct_pointer == 2)
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u, sizeof(*argument_%u)))\n"
                                    "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index);
                else if (library_buffer_parameter(other))
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u_result, sizeof(*argument_%u_result)))\n"
                                    "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index);
                else if (library_array_copyback(other) && other_index < index)
                    fprintf(output, "    if (%s(argument_%u, argument_%u_length * sizeof(*argument_%u),\n"
                                    "                               argument_%u, argument_%u_length * sizeof(*argument_%u)))\n"
                                    "        return MEO_LIBRARY_INVALID_ARGUMENT;\n",
                            overlap, index, index, index, other_index, other_index, other_index);
            }
        }
        fputs("    int entered = meo_library_context_enter(context);\n"
              "    if (entered != MEO_LIBRARY_OK) return entered;\n"
              "    call_state = calloc(1, sizeof(*call_state));\n"
              "    if (!call_state) {\n"
              "        meo_library_context_leave(context);\n"
              "        return MEO_LIBRARY_FAILED;\n"
              "    }\n"
              "    volatile int status = MEO_LIBRARY_OK;\n", output);
        if (copy_plan)
            emit_copyback_preflight(output, function);
        fputs("    jmp_buf fatal_boundary;\n"
              "    context->runtime.fatal_boundary = &fatal_boundary;\n"
              "    if (setjmp(fatal_boundary)) {\n"
              "        status = MEO_LIBRARY_FATAL;\n"
              "    } else {\n"
              "        MeoExceptionFrame exception;\n"
              "        meo_exception_frame_push(&exception, NULL);\n"
              "        if (setjmp(exception.target)) {\n"
              "            meo_exception_frame_pop(&exception);\n"
              "            if (!meo_pending_exception) meo_exception_forward();\n"
              "            if (meo_pending_exception->emergency_message) meo_exception_forward();\n"
              "            context->error = (MeoLibraryError){meo_pending_exception->name, meo_pending_exception->path, meo_pending_exception->line};\n"
              "            meo_exception_record_drop(&meo_pending_exception);\n"
              "            status = MEO_LIBRARY_EXCEPTION;\n"
              "        } else {\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "            call_state->buffer_%u = meo_native_buffer_new(&call_state->owner_%u, (int64_t)argument_%u_length);\n"
                                "            if (argument_%u_length) memcpy(call_state->buffer_%u->bytes, argument_%u, argument_%u_length);\n",
                        index, index, index, index, index, index, index);
            else if (parameter->type == TEXT)
                fprintf(output, "            meo_track_text(&call_state->owner_%u, &call_state->text_%u);\n"
                                "            meo_string_append(&call_state->text_%u, (MeoString){(const char *)argument_%u, argument_%u_length, 0});\n",
                        index, index, index, index, index);
            else if (library_collection_output(parameter)) {
                int tag = parameter->list_type;
                if (library_general_list(tag))
                    fprintf(output, "            meo_list_new_stored(&call_state->array_owner_%u, %s);\n",
                            index, emit_c_lowering_list_storage_arguments(tag));
                else if (map_or_set_tag(tag))
                    fprintf(output, "            meo_map_new_owner(&call_state->array_owner_%u, &meo_map_type_%d);\n",
                            index, -tag);
                else
                    fprintf(output, "            meo_list_new_owner(&call_state->array_owner_%u, &%s_type);\n",
                            index, emit_c_child_symbol(NULL, tag));
                fprintf(output, "            meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                                "            call_state->array_handle_%u = meo_weak_from_owner(call_state->array_owner_%u.object);\n",
                        index, index, index, index);
            } else if (library_array_output(parameter)) {
                Type element = library_array_element(parameter);
                if (library_nested_array(parameter))
                    fprintf(output,
                            "            call_state->array_list_%u = meo_list_new_owner(&call_state->array_owner_%u, &meo_embedded_list_type);\n"
                            "            meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "            call_state->array_handle_%u = meo_weak_from_owner((MeoObject *)call_state->array_list_%u);\n",
                            index, index, index, index, index, index);
                else {
                    fprintf(output,
                            "            call_state->array_list_%u = meo_list_new_stored(&call_state->array_owner_%u, sizeof(%s), %s);\n"
                            "            meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "            call_state->array_handle_%u = meo_weak_from_owner((MeoObject *)call_state->array_list_%u);\n",
                            index, index, emit_c_type(element), element == TEXT ? "meo_list_drop_text" : "NULL",
                            index, index, index, index);
                }
            } else if (library_collection_input(parameter)) {
                fprintf(output, "            if (argument_%u) {\n"
                                "                if (!%s_copy(&call_state->array_owner_%u, argument_%u, argument_%u_length)) {\n"
                                "                    meo_exception_frame_pop(&exception);\n"
                                "                    meo_cleanup_to(NULL);\n"
                                "                    status = MEO_LIBRARY_INVALID_ARGUMENT;\n"
                                "                    goto input_rejected;\n"
                                "                }\n"
                                "                meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                                "                call_state->array_handle_%u = meo_weak_from_owner(call_state->array_owner_%u.object);\n"
                                "            }\n",
                        index, input_name(function, index, 0), index, index, index, index, index, index, index);
            } else if (library_array_parameter(parameter)) {
                Type element = library_array_element(parameter);
                StructType *structure = struct_for_type(element);
                if (library_nested_array(parameter)) {
                    fprintf(output,
                            "            if (argument_%u) {\n"
                            "                call_state->array_list_%u = meo_list_new_owner(&call_state->array_owner_%u, &meo_embedded_list_type);\n"
                            "                meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                            "                call_state->array_handle_%u = meo_weak_from_owner((MeoObject *)call_state->array_list_%u);\n"
                            "                for (size_t row_%u = 0; row_%u < argument_%u_length; ++row_%u) {\n"
                            "                    meo_require_embedded(meo_list_append(call_state->array_list_%u, NULL));\n"
                            "                    MeoEmbeddedList *nested_row_%u = (MeoEmbeddedList *)call_state->array_list_%u->items[row_%u];\n"
                            "                    meo_list_configure_storage(nested_row_%u, sizeof(int32_t), NULL);\n"
                            "                    for (size_t item_%u = 0; item_%u < argument_%u[row_%u].length; ++item_%u) {\n"
                            "                        int32_t array_value_%u = argument_%u[row_%u].data[item_%u];\n"
                            "                        meo_require_list(meo_list_add_stored(nested_row_%u, &array_value_%u));\n"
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
                        "                call_state->array_list_%u = meo_list_new_stored(&call_state->array_owner_%u, sizeof(%s), %s);\n"
                        "                meo_track_weak(&call_state->weak_owner_%u, &call_state->array_handle_%u);\n"
                        "                call_state->array_handle_%u = meo_weak_from_owner((MeoObject *)call_state->array_list_%u);\n"
                        "                for (size_t item_%u = 0; item_%u < argument_%u_length; ++item_%u) {\n",
                        index, index, index, emit_c_type(element), element == TEXT ? "meo_list_drop_text" : "NULL",
                        index, index, index, index,
                        index, index, index, index);
                if (element == TEXT)
                    fprintf(output, "                    MeoString empty_%u = {0};\n"
                                    "                    meo_require_list(meo_list_add_stored(call_state->array_list_%u, &empty_%u));\n"
                                    "                    meo_string_append((MeoString *)meo_list_stored_at(call_state->array_list_%u, item_%u),\n"
                                    "                        (MeoString){(const char *)argument_%u[item_%u].data, argument_%u[item_%u].length, 0});\n",
                            index, index, index, index, index, index, index, index, index);
                else if (structure)
                    fprintf(output, "                    %s array_value_%u = %s(argument_%u[item_%u]);\n"
                                    "                    meo_require_list(meo_list_add_stored(call_state->array_list_%u, &array_value_%u));\n",
                            emit_c_type(element), index,
                            library_struct_helper(structure, "to_internal"),
                            index, index, index, index);
                else
                    fprintf(output, "                    %s array_value_%u = argument_%u[item_%u];\n"
                                    "                    meo_require_list(meo_list_add_stored(call_state->array_list_%u, &array_value_%u));\n",
                            emit_c_type(element), index, index, index, index, index);
                fputs("                }\n            }\n", output);
                }
            }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            StructType *structure = struct_for_type(parameter->type);
            if (structure && structure->managed)
                fprintf(output, "            %s converted_%u = {0}; MeoOwner guard_%u;\n"
                                "            meo_track_value(&guard_%u, &converted_%u, %s, NULL);\n"
                                "            if (!%s(&converted_%u, %sargument_%u)) {\n"
                                "                meo_exception_frame_pop(&exception);\n"
                                "                meo_cleanup_to(NULL);\n"
                                "                status = MEO_LIBRARY_INVALID_ARGUMENT;\n"
                                "                goto input_rejected;\n"
                                "            }\n",
                        emit_c_type(parameter->type), index, index, index, index,
                        emit_c_struct_helper(parameter->type, "meo_struct_drop_"),
                        library_struct_helper(structure, "read"), index,
                        parameter->library_struct_pointer ? "*" : "", index);
            else if (structure)
                fprintf(output, "            %s converted_%u = %s(%sargument_%u);\n",
                        emit_c_type(parameter->type),
                        index, library_struct_helper(structure, "to_internal"),
                        parameter->library_struct_pointer ? "*" : "", index);
        }
        fputs("            context->error = (MeoLibraryError){0};\n", output);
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
        fputs(");\n            meo_exception_frame_pop(&exception);\n", output);
        if (managed)
            fprintf(output, "            MeoOwner result_guard;\n"
                            "            meo_track_value(&result_guard, &value, %s, NULL);\n",
                    emit_c_struct_helper(managed->type, "meo_struct_drop_"));
        fputs("            if (status == MEO_LIBRARY_OK) {\n", output);
        if (managed) {
            const char *pack = library_struct_helper(managed, "pack");
            fprintf(output,
                    "            size_t total = sizeof(*result->data), used = total;\n"
                    "            MeoLibraryArray *entry = calloc(1, sizeof(*entry));\n"
                    "            call_state->managed_result = entry;\n"
                    "            if (!entry || !%s(&value, NULL, NULL, SIZE_MAX, &total))\n"
                    "                status = MEO_LIBRARY_FAILED;\n"
                    "            else {\n"
                    "                entry->data = calloc(1, total);\n"
                    "                entry->length = 1;\n"
                    "                entry->element_size = sizeof(*result->data);\n"
                    "                entry->element_type = %d;\n"
                    "                if (!entry->data || !%s(&value, entry->data, entry->data, total, &used) || used != total)\n"
                    "                    status = MEO_LIBRARY_FAILED;\n"
                    "                else status = meo_library_array_next_token(&entry->token);\n"
                    "            }\n", pack, 0x10000000 + managed->type, pack);
        }
        if (function->type == TEXT)
            fputs("                status = meo_library_buffer_copy(&call_state->staged_text_result, value.bytes, value.length);\n"
                  "                meo_string_release(&value);\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "                if (status == MEO_LIBRARY_OK)\n"
                                "                    status = meo_library_buffer_copy(&call_state->staged_buffer_%u, call_state->buffer_%u->bytes, call_state->buffer_%u->length);\n",
                        index, index, index);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index) {
            if (!library_array_copyback(parameter))
                continue;
            if (library_collection_copyback(parameter)) {
                fprintf(output, "                if (!status && argument_%u && !%s_stage(plan,\n"
                                "                    call_state->array_owner_%u.object, argument_%u, argument_%u_length))\n"
                                "                    status = MEO_LIBRARY_FAILED;\n",
                        index, input_name(function, index, 0), index, index, index);
                continue;
            }
            Type element = library_array_element(parameter);
            StructType *structure = struct_for_type(element);
            fprintf(output, "                if (argument_%u &&\n"
                            "                    meo_list_count(call_state->array_list_%u) != (int64_t)argument_%u_length)\n"
                            "                    status = MEO_LIBRARY_FAILED;\n"
                            "                if (status == MEO_LIBRARY_OK && argument_%u_length) {\n"
                            "                    call_state->array_copy_%u = malloc(argument_%u_length * sizeof(*argument_%u));\n"
                            "                    if (!call_state->array_copy_%u) status = MEO_LIBRARY_FAILED;\n"
                            "                }\n"
                            "                if (status == MEO_LIBRARY_OK && argument_%u_length) {\n"
                            "                    for (size_t item_%u = 0; item_%u < argument_%u_length; ++item_%u) {\n",
                    index, index, index, index, index, index, index, index, index, index,
                    index, index, index);
            if (structure)
                fprintf(output, "                        %s public_value_%u = %s(*(const %s *)meo_list_stored_at(call_state->array_list_%u, item_%u));\n",
                        library_array_element_c_type(element, 0), index,
                        library_struct_helper(structure, "to_public"),
                        emit_c_type(element), index, index);
            else
                fprintf(output, "                        %s public_value_%u = *(const %s *)meo_list_stored_at(call_state->array_list_%u, item_%u);\n",
                        library_array_element_c_type(element, 0), index,
                        emit_c_type(element), index, index);
            if (structure)
                fprintf(output, "                        if (!%s(public_value_%u)) status = MEO_LIBRARY_FAILED;\n",
                        library_struct_helper(structure, "valid"), index);
            else if (element == CHAR4)
                fprintf(output, "                        if (!meo_char4_valid(public_value_%u)) status = MEO_LIBRARY_FAILED;\n",
                        index);
            fprintf(output, "                        if (status == MEO_LIBRARY_OK)\n"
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
                        "                if (status == MEO_LIBRARY_OK) {\n"
                        "                    MeoObject *root = call_state->array_owner_%u.object;\n"
                        "                    size_t total = 0, used = 0;\n"
                        "                    MeoLibraryArray *entry = calloc(1, sizeof(*entry));\n"
                        "                    call_state->array_result_entry_%u = entry;\n"
                        "                    if (!entry || !%s_0_pack(root, NULL, SIZE_MAX, &total, NULL, NULL))\n"
                        "                        status = MEO_LIBRARY_FAILED;\n"
                        "                    else {\n"
                        "                        entry->data = total ? malloc(total) : NULL;\n"
                        "                        call_state->array_result_data_%u = entry->data;\n"
                        "                        entry->length = ((%s *)root)->count;\n"
                        "                        entry->element_size = sizeof(*argument_%u_result->data);\n"
                        "                        entry->element_type = %d;\n"
                        "                        if ((total && !entry->data) ||\n"
                        "                            !%s_0_pack(root, entry->data, total, &used, NULL, NULL) || used != total)\n"
                        "                            status = MEO_LIBRARY_FAILED;\n"
                        "                        else status = meo_library_array_next_token(&entry->token);\n"
                        "                    }\n"
                        "                }\n",
                        index, index, prefix, index, map_or_set_tag(parameter->list_type) ? "MeoValueMap" : "MeoEmbeddedList",
                        index, library_array_registry_type(parameter), prefix);
                continue;
            }
            Type element = library_array_element(parameter);
            StructType *structure = struct_for_type(element);
            const char *public_type = library_array_element_c_type(element, 0);
            if (library_nested_array(parameter)) {
                fprintf(output,
                        "                if (status == MEO_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                        "                    if (!call_state->array_result_entry_%u) status = MEO_LIBRARY_FAILED;\n"
                        "                }\n"
                        "                if (status == MEO_LIBRARY_OK)\n"
                        "                    status = %s(call_state->array_list_%u,\n"
                        "                        &call_state->array_result_data_%u);\n"
                        "                if (status == MEO_LIBRARY_OK)\n"
                        "                    status = meo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                        "                if (status == MEO_LIBRARY_OK) {\n"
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
                        "                if (status == MEO_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                        "                    if (!call_state->array_result_entry_%u) status = MEO_LIBRARY_FAILED;\n"
                        "                }\n"
                        "                if (status == MEO_LIBRARY_OK)\n"
                        "                    status = meo_library_string_array_copy(call_state->array_list_%u, &call_state->array_result_data_%u);\n"
                        "                if (status == MEO_LIBRARY_OK)\n"
                        "                    status = meo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                        "                if (status == MEO_LIBRARY_OK) {\n"
                        "                    call_state->array_result_entry_%u->data = call_state->array_result_data_%u;\n"
                        "                    call_state->array_result_entry_%u->length = call_state->array_list_%u->count;\n"
                        "                    call_state->array_result_entry_%u->element_size = sizeof(MeoLibraryStringView);\n"
                        "                    call_state->array_result_entry_%u->element_type = %d;\n"
                        "                }\n",
                        index, index, index, index, index, index, index, index,
                        index, index, index, index, element);
                continue;
            }
            fprintf(output,
                    "                int64_t array_count_%u = meo_list_count(call_state->array_list_%u);\n"
                    "                if (array_count_%u < 0 || (uint64_t)array_count_%u >\n"
                    "                    (uint64_t)(SIZE_MAX / sizeof(%s))) status = MEO_LIBRARY_FAILED;\n"
                    "                if (status == MEO_LIBRARY_OK) {\n"
                    "                    call_state->array_result_entry_%u = calloc(1, sizeof(*call_state->array_result_entry_%u));\n"
                    "                    if (!call_state->array_result_entry_%u) status = MEO_LIBRARY_FAILED;\n"
                    "                }\n"
                    "                if (status == MEO_LIBRARY_OK && array_count_%u) {\n"
                    "                    call_state->array_result_data_%u = malloc((size_t)array_count_%u * sizeof(%s));\n"
                    "                    if (!call_state->array_result_data_%u) status = MEO_LIBRARY_FAILED;\n"
                    "                }\n"
                    "                if (status == MEO_LIBRARY_OK) {\n"
                    "                    for (int64_t item_%u = 0; item_%u < array_count_%u; ++item_%u) {\n",
                    index, index, index, index, public_type, index, index, index,
                    index, index, index, public_type, index, index, index, index, index);
            if (structure)
                fprintf(output,
                        "                        %s public_value_%u = %s(*(const %s *)meo_list_stored_at(call_state->array_list_%u, (size_t)item_%u));\n",
                        public_type, index, library_struct_helper(structure, "to_public"),
                        emit_c_type(element), index, index);
            else
                fprintf(output,
                        "                        %s public_value_%u = *(const %s *)meo_list_stored_at(call_state->array_list_%u, (size_t)item_%u);\n",
                        public_type, index, emit_c_type(element), index, index);
            if (structure)
                fprintf(output, "                        if (!%s(public_value_%u)) status = MEO_LIBRARY_FAILED;\n",
                        library_struct_helper(structure, "valid"), index);
            else if (element == CHAR4)
                fprintf(output, "                        if (!meo_char4_valid(public_value_%u)) status = MEO_LIBRARY_FAILED;\n",
                        index);
            fprintf(output,
                    "                        if (status == MEO_LIBRARY_OK)\n"
                    "                            ((%s *)call_state->array_result_data_%u)[item_%u] = public_value_%u;\n"
                    "                        else break;\n"
                    "                    }\n"
                    "                }\n"
                    "                if (status == MEO_LIBRARY_OK) {\n"
                    "                    status = meo_library_array_next_token(&call_state->array_result_entry_%u->token);\n"
                    "                    if (status == MEO_LIBRARY_OK) {\n"
                    "                        call_state->array_result_entry_%u->data = call_state->array_result_data_%u;\n"
                    "                        call_state->array_result_entry_%u->length = (size_t)array_count_%u;\n"
                    "                        call_state->array_result_entry_%u->element_size = sizeof(%s);\n"
                    "                        call_state->array_result_entry_%u->element_type = %d;\n"
                    "                    }\n"
                    "                }\n",
                    public_type, index, index, index, index, index, index, index,
                    index, index, public_type, index, element);
        }
        fputs("            meo_cleanup_to(NULL);\n", output);
        if (function->type == CHAR4)
            fputs("            if (status == MEO_LIBRARY_OK && !meo_char4_valid(value))\n"
                  "                status = MEO_LIBRARY_FAILED;\n", output);
        else if (!managed && struct_for_type(function->type)) {
            StructType *structure = struct_for_type(function->type);
            fprintf(output, "            %s staged_struct_result = %s(value);\n"
                            "            if (status == MEO_LIBRARY_OK && !%s(staged_struct_result))\n"
                            "                status = MEO_LIBRARY_FAILED;\n",
                    library_image_struct_type(structure),
                    library_struct_helper(structure, "to_public"),
                    library_struct_helper(structure, "valid"));
        }
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (parameter->library_struct_pointer == 2) {
                StructType *structure = struct_for_type(parameter->type);
                fprintf(output, "            %s staged_struct_%u = %s(converted_%u);\n"
                                "            if (status == MEO_LIBRARY_OK && !%s(staged_struct_%u))\n"
                                "                status = MEO_LIBRARY_FAILED;\n",
                        library_image_struct_type(structure), index,
                        library_struct_helper(structure, "to_public"), index,
                        library_struct_helper(structure, "valid"), index);
            }
        fputs("            if (status == MEO_LIBRARY_OK) {\n", output);
        if (function->type == TEXT)
            fputs("                *result = call_state->staged_text_result;\n"
                  "                call_state->staged_text_result = (MeoLibraryBuffer){0};\n", output);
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
                                "                call_state->staged_buffer_%u = (MeoLibraryBuffer){0};\n",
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
              "                meo_cleanup_to(NULL);\n"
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
            fputs("    meo_copy_finish(plan, status == MEO_LIBRARY_OK);\n", output);
        if (managed)
            fputs("    if (call_state->managed_result) {\n"
                  "        free(call_state->managed_result->data);\n"
                  "        free(call_state->managed_result);\n"
                  "    }\n", output);
        fputs("    if (meo_owners || meo_exception_frames || meo_pending_exception ||\n"
              "        meo_catch_context || meo_pending_expirations) abort();\n"
              "    context->runtime.fatal_boundary = NULL;\n"
              "    free(call_state);\n"
              "    meo_library_context_leave(context);\n"
              "    return status;\n"
              "}\n", output);
    }
    fputs("#endif\n", output);
}
