#include "emit_c_struct.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <string.h>

static void emit_managed_struct(FILE *output, StructType *structure, const char *name) {
    Type type = structure->type;
    const char *drop = emit_c_struct_helper(type, "vo_struct_drop_");
    const char *try_copy = emit_c_struct_helper(type, "vo_struct_try_copy_");
    fprintf(output, "static void %s(void *slot) {\n    %s *value = slot;\n", drop, name);
    for (Binding *field = structure->fields; field; field = field->next)
        emit_c_drop_storage(output, emit_c_format("value->%s", emit_c_name("vo_field_", field->name)), field->type);
    fputs("}\n\n", output);

    /* Keep both operands untouched until every field has been copied. */
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = {0};\n", try_copy, name, name, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = emit_c_name("vo_field_", field->name);
        const char *staged = emit_c_format("staged.%s", member);
        const char *source = emit_c_format("source->%s", member);
        if (base_value_type(field->type) == TEXT) {
            if (field->type == NULL_TEXT)
                fprintf(output, "    %s.present = %s.present;\n", staged, source);
            fprintf(output, "    if (!vo_string_try_clone(&%s, %s)) goto failed;\n",
                    emit_c_text_slot(staged, field->type), emit_c_text_slot(source, field->type));
        } else if (emit_c_managed_struct(field->type)) {
            fprintf(output, "    if (!%s(&%s, &%s)) goto failed;\n",
                    emit_c_struct_helper(field->type, "vo_struct_try_copy_"), staged, source);
        } else {
            fprintf(output, "    %s = %s;\n", staged, source);
        }
    }
    fprintf(output, "    %s(destination);\n    *destination = staged;\n    return 1;\n"
                    "failed:\n    %s(&staged);\n    return 0;\n}\n\n", drop, drop);
    fprintf(output, "static %s %s(%s source) {\n    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) vo_string_failure();\n    return copy;\n}\n\n",
            name, emit_c_struct_helper(type, "vo_struct_copy_"), name, name, try_copy);
    fprintf(output, "static %s %s(%s *slot) {\n    %s value = *slot;\n"
                    "    *slot = (%s){0};\n    return value;\n}\n\n",
            name, emit_c_struct_helper(type, "vo_struct_take_"), name, name, name);
    if (emit_c_has_callable_weak_references(structure)) {
        fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                        "    %s *value = payload;\n",
                emit_c_struct_weak_visitor(type), name);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(base_value_type(field->type));
            if (nested && emit_c_has_callable_weak_references(nested))
                fprintf(output, "    %s(&value->%s, visit);\n",
                        emit_c_struct_weak_visitor(field->type), emit_c_name("vo_field_", field->name));
        }
        fputs("}\n\n", output);
    }
}

static void emit_callable_type(FILE *output, StructType *callable, const char *name) {
    fprintf(output, "typedef struct %s {\n"
                    "    VoWeakControl *target;\n"
                    "    %s (*invoke)(VoWeakControl *",
            name, emit_c_type(callable->callable_result));
    for (CallableParameter *parameter = callable->callable_parameters;
         parameter; parameter = parameter->next)
        fprintf(output, ", %s", emit_c_type(parameter->type));
    fprintf(output, ");\n} %s;\n", name);

    fprintf(output, "static void %s(void *payload) {\n"
                    "    %s *value = payload;\n"
                    "    vo_weak_release(value->target);\n"
                    "    *value = (%s){0};\n"
                    "}\n\n",
            emit_c_struct_helper(callable->type, "vo_struct_drop_"), name, name);
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = *source;\n"
                    "    if (staged.target && !vo_weak_retain(staged.target)) return 0;\n"
                    "    %s(destination);\n"
                    "    *destination = staged;\n"
                    "    return 1;\n"
                    "}\n\n",
            emit_c_struct_helper(callable->type, "vo_struct_try_copy_"), name, name, name,
            emit_c_struct_helper(callable->type, "vo_struct_drop_"));
    fprintf(output, "static %s %s(%s source) {\n"
                    "    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) vo_weak_failure();\n"
                    "    return copy;\n"
                    "}\n\n",
            name, emit_c_struct_helper(callable->type, "vo_struct_copy_"), name, name,
            emit_c_struct_helper(callable->type, "vo_struct_try_copy_"));
    fprintf(output, "static %s %s(%s *slot) {\n"
                    "    %s value = *slot;\n"
                    "    *slot = (%s){0};\n"
                    "    return value;\n"
                    "}\n\n",
            name, emit_c_struct_helper(callable->type, "vo_struct_take_"), name, name, name);
    fprintf(output, "static int %s(%s left, %s right) {\n"
                    "    return left.target == right.target && left.invoke == right.invoke;\n"
                    "}\n\n",
            emit_c_symbol("vo_struct_equal_", callable->name), name, name);
    fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                    "    visit(((%s *)payload)->target);\n"
                    "}\n\n",
            emit_c_struct_weak_visitor(callable->type), name);
}

void emit_c_struct(FILE *output, StructType *structure) {
    if (structure->native_opaque) {
        fprintf(output, "typedef struct %s %s;\n", structure->name.text, emit_c_type(structure->type));
        return;
    }
    if (structure->enum_type)
        return;
    const char *name = emit_c_type(structure->type);
    if (structure->callable_type) {
        emit_callable_type(output, structure, name);
        return;
    }
    if (structure->native_struct) {
        fprintf(output, "typedef struct %s %s;\n", structure->name.text, name);
    } else {
        fprintf(output, "typedef struct %s {\n", name);
        if (!structure->fields)
            fputs("    uint8_t empty;\n", output);
        for (Binding *field = structure->fields; field; field = field->next)
            fprintf(output, "    %s %s;\n", emit_c_type(field->type), emit_c_name("vo_field_", field->name));
        fprintf(output, "} %s;\n", name);
    }
    Type optional = nullable_type(structure->type);
    if (optional)
        fprintf(output, "typedef struct { uint8_t present; %s value; } %s;\n",
                name, emit_c_type(optional));
    if (structure->managed)
        emit_managed_struct(output, structure, name);
    if (optional && structure->managed) {
        const char *nullable = emit_c_type(optional);
        const char *drop = emit_c_struct_helper(optional, "vo_struct_drop_");
        const char *copy = emit_c_struct_helper(optional, "vo_struct_try_copy_");
        fprintf(output, "static void %s(void *slot) {\n"
                        "    %s *value = slot;\n"
                        "    %s(&value->value);\n"
                        "    value->present = 0;\n}\n\n",
                drop, nullable, emit_c_struct_helper(structure->type, "vo_struct_drop_"));
        fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                        "    %s staged = {0};\n"
                        "    if (source->present && !%s(&staged.value, &source->value)) return 0;\n"
                        "    staged.present = source->present;\n"
                        "    %s(destination);\n"
                        "    *destination = staged;\n"
                        "    return 1;\n}\n\n",
                copy, nullable, nullable, nullable,
                emit_c_struct_helper(structure->type, "vo_struct_try_copy_"), drop);
        fprintf(output, "static %s %s(%s source) {\n"
                        "    %s copy = {0};\n"
                        "    if (!%s(&copy, &source)) vo_string_failure();\n"
                        "    return copy;\n}\n\n",
                nullable, emit_c_struct_helper(optional, "vo_struct_copy_"), nullable, nullable, copy);
        fprintf(output, "static %s %s(%s *slot) {\n"
                        "    %s value = *slot;\n"
                        "    *slot = (%s){0};\n"
                        "    return value;\n}\n\n",
                nullable, emit_c_struct_helper(optional, "vo_struct_take_"), nullable, nullable, nullable);
        if (emit_c_has_callable_weak_references(structure))
            fprintf(output, "static void %s(void *payload, VoWeakReferenceVisitor visit) {\n"
                            "    %s *value = payload;\n"
                            "    if (value->present) %s(&value->value, visit);\n}\n\n",
                    emit_c_struct_weak_visitor(optional), nullable, emit_c_struct_weak_visitor(structure->type));
    }

    fprintf(output, "static int %s(%s left, %s right) {\n",
            emit_c_symbol("vo_struct_equal_", structure->name), name, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = emit_c_field_name(field);
        Value left = emit_c_unpack_storage((Value){emit_c_format("left.%s", member), field->type}, NULL);
        Value right = emit_c_unpack_storage((Value){emit_c_format("right.%s", member), field->type}, NULL);
        fprintf(output, "    if (!(%s)) return 0;\n", emit_c_value_equality(left, right));
    }
    fputs("    return 1;\n}\n\n", output);
    if (map_types && map_key_supported(structure->type)) {
        fprintf(output, "static uint64_t %s(%s key, uint64_t seed) {\n",
                emit_c_symbol("vo_struct_hash_", structure->name), name);
        for (Binding *field = structure->fields; field; field = field->next) {
            const char *member = emit_c_format("key.%s", emit_c_field_name(field));
            fprintf(output, "    seed = %s;\n", emit_c_map_hash_code(field->type, member, "seed"));
        }
        fputs("    return seed;\n}\n\n", output);
    }
}

void emit_c_exception_type(FILE *output, StructType *structure) {
    const char *type = emit_c_type(structure->type);
    const char *drop = "NULL";
    if (structure->managed) {
        drop = emit_c_symbol("vo_exception_drop_", structure->name);
        fprintf(output, "static void %s(void *payload) {\n"
                        "    %s((%s *)payload);\n"
                        "}\n\n",
                drop, emit_c_struct_helper(structure->type, "vo_struct_drop_"), type);
    }
    fprintf(output,
            "static void %s(%s value, const char *path, int line) {\n"
            "    VoExceptionRecord *record = malloc(sizeof(*record));\n"
            "    %s *payload = malloc(sizeof(*payload));\n"
            "    if (!record || !payload) {\n"
            "        free(record);\n"
            "        free(payload);\n",
            emit_c_symbol("vo_throw_", structure->name), type, type);
    if (structure->managed)
        fprintf(output, "        %s(&value);\n", emit_c_struct_helper(structure->type, "vo_struct_drop_"));
    fputs("        fputs(\"VO4 exception storage failed\\n\", stderr);\n"
          "        vo_cleanup_and_exit();\n"
          "    }\n"
          "    *payload = value;\n"
          "    *record = (VoExceptionRecord){\n",
          output);
    fprintf(output, "        .type = %u,\n"
                    "        .name = %s,\n"
                    "        .path = path,\n"
                    "        .line = line,\n"
                    "        .payload = payload,\n"
                    "        .drop_payload = %s\n"
                    "    };\n"
                    "    vo_exception_raise_record(record);\n"
                    "}\n\n",
            (unsigned)structure->type,
            emit_c_quoted_text(structure->name.text, structure->name.text + strlen(structure->name.text)), drop);
}

