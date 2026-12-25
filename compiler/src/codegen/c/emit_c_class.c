#include "emit_c_class.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

void emit_c_class(FILE *output, Class *class_type) {
    if (class_type->interface_type)
        return;
    const char *name = emit_c_symbol("meo_class_", class_type->name);
    if (class_type->channel_message) {
        fprintf(output, "typedef MeoChannel %s;\n"
                        "static const MeoTypeInfo %s_type = {sizeof(MeoChannel), meo_channel_destroy, NULL};\n",
                name, name);
        return;
    }
    if (class_type->task_result) {
        fprintf(output, "typedef MeoTaskHandle %s;\n"
                        "static const MeoTypeInfo %s_type = {sizeof(MeoTaskHandle), meo_task_destroy, NULL};\n",
                name, name);
        return;
    }
    const char *release = "NULL";
    const char *base = class_type->base ? emit_c_symbol("meo_class_", class_type->base->name) : NULL;
    fprintf(output, "typedef struct %s {\n", name);
    if (base)
        fprintf(output, "    %s base;\n", base);
    else
        fputs("    MeoObject header;\n", output);
    for (Binding *field = class_type->fields; field; field = field->next) {
        fprintf(output, "    %s %s;\n", emit_c_type(field->type), emit_c_name("meo_field_", field->name));
        if (field->callable_signature)
            fprintf(output, "    %s %s;\n",
                    emit_c_type(field->callable_signature->type),
                    emit_c_name("meo_callback_", field->name));
    }
    fprintf(output, "} %s;\n", name);
    for (Binding *field = class_type->fields; field; field = field->next) {
        if (field->type != WEAK && !emit_c_managed_value(field->type) &&
            !field->callable_signature)
            continue;
        if (equal(release, "NULL")) {
            release = emit_c_symbol("meo_release_fields_", class_type->name);
            fprintf(output, "static void %s(MeoObject *header) {\n    %s *object = (%s *)header;\n",
                    release, name, name);
        }
        const char *slot = emit_c_format("object->%s", emit_c_name("meo_field_", field->name));
        if (field->type == WEAK)
            fprintf(output, "    meo_weak_release(%s);\n", slot);
        else if (field->callable_signature)
            emit_c_drop_storage(output, emit_c_format("object->%s", emit_c_name("meo_callback_", field->name)),
                                field->callable_signature->type);
        else
            emit_c_drop_storage(output, slot, field->type);
    }
    if (!equal(release, "NULL"))
        fputs("}\n", output);
    const char *visit = "NULL";
    for (Binding *field = class_type->fields; field; field = field->next)
        if (field->type == WEAK || field->callable_signature ||
            !equal(emit_c_struct_weak_visitor(field->type), "NULL")) {
            visit = emit_c_symbol("meo_visit_weak_refs_", class_type->name);
            fprintf(output, "#ifdef MEO_RUNTIME_VALIDATE\n"
                            "static void %s(MeoObject *header, MeoWeakReferenceVisitor visit) {\n"
                            "    %s *object = (%s *)header;\n",
                    visit, name, name);
            for (Binding *weak_field = class_type->fields; weak_field; weak_field = weak_field->next) {
                if (weak_field->type == WEAK)
                    fprintf(output, "    visit(object->%s);\n",
                            emit_c_name("meo_field_", weak_field->name));
                else if (weak_field->callable_signature)
                    fprintf(output, "    visit(object->%s.target);\n",
                            emit_c_name("meo_callback_", weak_field->name));
                else if (!equal(emit_c_struct_weak_visitor(weak_field->type), "NULL"))
                    fprintf(output, "    %s(&object->%s, visit);\n",
                            emit_c_struct_weak_visitor(weak_field->type),
                            emit_c_name("meo_field_", weak_field->name));
            }
            fputs("}\n#endif\n", output);
            break;
        }
    fputs("#ifdef MEO_RUNTIME_VALIDATE\n", output);
    fprintf(output, "static const MeoTypeInfo %s_type = {sizeof(%s), %s, %s, %s};\n",
            name, name, release, base ? emit_c_format("&%s_type", base) : "NULL", visit);
    fputs("#else\n", output);
    fprintf(output, "static const MeoTypeInfo %s_type = {sizeof(%s), %s, %s};\n"
                    "#endif\n\n",
            name, name, release, base ? emit_c_format("&%s_type", base) : "NULL");
}
