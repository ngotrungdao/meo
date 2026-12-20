#include "emit_c_dispatch.h"
#include "emit_c_lowering.h"
#include "emit_c_callable.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

int emit_c_direct_struct_receiver(Function *function) {
    return function->mutates_receiver || function == function->struct_owner->constructor;
}

int emit_c_is_entry(Function *function) {
    return !function->owner && !function->struct_owner && equal(function->name.text, "main");
}

const char *emit_c_entry_return(void) {
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_process)
            return "    return vo_process_return_status();\n";
    return "    return 0;\n";
}

const char *emit_c_parameter_name(Binding *parameter) {
    const char *prefix = parameter->type == WEAK || emit_c_managed_value(parameter->type) ?
                         "vo_arg_" : "vo_v_";
    return emit_c_name(prefix, parameter->name);
}

int emit_c_has_library_inout(Function *function) {
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->library_struct_pointer == 2)
            return 1;
    return 0;
}

const char *emit_c_inout_name(Function *function) {
    const char *name = emit_c_format("%s_inout", emit_c_function_name(function));
    for (;;) {
        int conflict = 0;
        for (Function *other = functions; other; other = other->next)
            if (other->external && equal(other->name.text, name)) {
                conflict = 1;
                break;
            }
        if (!conflict)
            return name;
        name = emit_c_format("%s_", name);
    }
}

void emit_c_inout_copyback(FILE *output, Function *function) {
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->library_struct_pointer == 2)
            fprintf(output, "    *%s = %s;\n",
                    emit_c_name("vo_inout_", parameter->name), emit_c_parameter_name(parameter));
}

static void named_signature(FILE *output, Function *function, const char *name, int inout) {
    if (emit_c_is_entry(function)) {
        for (Function *candidate = functions; candidate; candidate = candidate->next)
            if (candidate->builtin_process) {
                fputs("#ifdef __linux__\nint VO4_ENTRY(int vo_argc, char **vo_argv)\n"
                      "#else\nint VO4_ENTRY(void)\n#endif\n", output);
                return;
            }
        fputs("int VO4_ENTRY(void)", output);
        return;
    }
    Type result = function->external ? function->external_result : function->type;
    StructType *result_struct = function->external ? struct_for_type(result) : NULL;
    const char *result_type = function->native_result_release.text ? "void" :
                              result_struct ? emit_c_format("struct %s", result_struct->name.text) :
                              function->external && result == BOOL ? "_Bool" : emit_c_type(result);
    if (function->external_borrowed_result || function->external_owned_result || function->external_erased_result)
        fprintf(output, "%s%s *%s(", (function->external_borrowed_result == 2 ||
                                       function->external_owned_result == 2 ||
                                       function->external_erased_result == 2) ? "const " : "",
                result_type, name);
    else
        fprintf(output, "%s %s(", result_type, name);
    if (function->native_result_release.text) {
        fputs("VoOwner *vo_result_owner", output);
        if (function->owner && !function->static_method)
            fputs(", VoWeakControl *vo_this_arg", output);
        if (function->parameters)
            fputs(", ", output);
    } else if (function->closure_invoke) {
        fputs(function->task_body ? "VoObject *vo_closure_arg" : "VoWeakControl *vo_closure_arg", output);
        if (function->parameters)
            fputs(", ", output);
    } else if (function->struct_owner && !function->static_method) {
        fprintf(output, "%s %svo_struct_receiver",
                emit_c_type(function->struct_owner->type), emit_c_direct_struct_receiver(function) ? "*" : "");
        if (function->parameters)
            fputs(", ", output);
    } else if (function->owner && !function->static_method) {
        if (function == function->owner->constructor)
            fprintf(output, "%s *vo_this_arg", emit_c_symbol("vo_class_", function->owner->name));
        else
            fputs("VoWeakControl *vo_this_arg", output);
        if (function->parameters)
            fputs(", ", output);
    }
    else if (!function->parameters)
        fputs("void", output);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        if (parameter->resource_mode) {
            fprintf(output, "VoNativeResource *%s", emit_c_name("vo_arg_", parameter->name));
            if (parameter->next) fputs(", ", output);
            continue;
        }
        if (parameter->type == C_CALLBACK_INT64 || parameter->type == C_CALLBACK_DONE) {
            fprintf(output, parameter->type == C_CALLBACK_INT64 ?
                    "int (*%s)(void *, int64_t)%s" : "void (*%s)(void *)%s",
                    emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            continue;
        }
        if (parameter->native_string_depth) {
            if (parameter->native_string_depth < 0)
                fputs("const char *const *", output);
            else
                fprintf(output, "const struct vo4_utf8_view_%d *", parameter->native_string_depth);
            fprintf(output, "%s%s", emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            continue;
        }
        if (parameter->native_pointer || parameter->native_erased_pointer) {
            StructType *structure = struct_for_type(parameter->type);
            const char *type = structure ? emit_c_format("struct %s", structure->name.text) :
                               parameter->type == BOOL ? "_Bool" :
                               emit_c_type(parameter->type);
            if (parameter->native_pointer && parameter->native_erased_pointer)
                fprintf(output, "%s%s *%s *%s%s",
                        parameter->native_erased_pointer == 2 ? "const " : "", type,
                        parameter->native_pointer == 1 ? " const" : "",
                        emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            else
                fprintf(output, "%s%s *%s%s", (parameter->native_pointer == 1 ||
                        parameter->native_erased_pointer == 2) ? "const " : "",
                        type, emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            continue;
        }
        StructType *native_struct = function->external ? struct_for_type(parameter->type) : NULL;
        const char *type = native_struct ? emit_c_format("struct %s", native_struct->name.text) :
                           parameter->type == OBJECT && parameter->list_type == LIST_NATIVE_BUFFER ?
                           "VoNativeBuffer *" : function->external && parameter->type == BOOL ?
                           "_Bool" : emit_c_type(parameter->type);
        fprintf(output, "%s %s%s", type,
                emit_c_parameter_name(parameter),
                parameter->next ? ", " : "");
    }
    if (inout)
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            if (parameter->library_struct_pointer == 2)
                fprintf(output, ", %s *%s", emit_c_type(parameter->type),
                        emit_c_name("vo_inout_", parameter->name));
    fputc(')', output);
}

void emit_c_signature(FILE *output, Function *function) {
    if (!function->external && !emit_c_is_entry(function))
        fputs("VO4_INTERNAL ", output);
    named_signature(output, function, emit_c_function_name(function), 0);
}

void emit_c_inout_signature(FILE *output, Function *function) {
    fputs("VO4_INTERNAL ", output);
    named_signature(output, function, emit_c_inout_name(function), 1);
}

Function *emit_c_interface_implementation(InterfaceImplementation *implementations, Function *root, Class *class_type) {
    for (InterfaceImplementation *entry = implementations; entry; entry = entry->next)
        if (entry->root == root && entry->class_type == class_type)
            return entry->method;
    return NULL;
}

void emit_c_virtual_dispatch(FILE *output, InterfaceImplementation *implementations, Function *root) {
    const char *arguments = "vo_this_arg";
    for (Binding *parameter = root->parameters; parameter; parameter = parameter->next)
        arguments = emit_c_format("%s, %s", arguments,
                           emit_c_parameter_name(parameter));
    fputs("VO4_INTERNAL ", output);
    named_signature(output, root, emit_c_dispatch_name(root), 0);
    fputs(" {\n"
          "    VoObject *receiver = vo_weak_target(vo_this_arg);\n"
          "    if (!receiver) abort();\n"
          "    for (const VoTypeInfo *type = receiver->type; type; type = type->base_type) {\n", output);
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        Function *method = find_method(class_type, root->name.text);
        if (!method || method->static_method || method->abstract_method || class_type->interface_type)
            continue;
        if (root->owner->interface_type) {
            if (class_type->abstract_class || !implements_interface(class_type, root->owner))
                continue;
            if (root->generic_origin) {
                method = emit_c_interface_implementation(implementations, root, class_type);
                if (!method)
                    fail("missing generic interface specialization for '%s'", root->name.text);
            }
        } else if (method->owner != class_type || method->virtual_root != root) {
            continue;
        }
        emit_c_note_dispatch_target(root, method);
        fprintf(output, "        if (type == &%s_type) {\n",
                emit_c_symbol("vo_class_", class_type->name));
        fprintf(output, "            %s%s(%s);\n",
                root->type == VOID ? "" : "return ", emit_c_function_name(method), arguments);
        if (root->type == VOID)
            fputs("            return;\n", output);
        fputs("        }\n", output);
    }
    fputs("    }\n    abort();\n}\n\n", output);
}

struct InterfaceCast {
    Class *type;
    struct InterfaceCast *next;
};

const char *emit_c_type_match(FILE *output, int *temporary_id, InterfaceCast **casts,
                              const char *target, Class *matched) {
    const char *check = emit_c_format("vo_type_match_%u", (unsigned)++(*temporary_id));
    if (matched->interface_type) {
        InterfaceCast *entry = *casts;
        while (entry && entry->type != matched)
            entry = entry->next;
        if (!entry) {
            entry = allocate(sizeof(*entry));
            *entry = (InterfaceCast){matched, *casts};
            *casts = entry;
        }
        fprintf(output, "    uint8_t %s = %s && %s(%s);\n", check, target,
                emit_c_symbol("vo_cast_interface_", matched->name), target);
    } else {
        const char *type = emit_c_format("vo_type_info_%u", (unsigned)++(*temporary_id));
        fprintf(output, "    uint8_t %s = 0;\n"
                        "    for (const VoTypeInfo *%s = %s ? %s->type : NULL; %s; %s = %s->base_type)\n"
                        "        if (%s == &%s_type) %s = 1;\n",
                check, type, target, target, type, type, type,
                type, emit_c_symbol("vo_class_", matched->name), check);
    }
    return check;
}

void emit_c_interface_casts(FILE *output, InterfaceCast *casts) {
    for (InterfaceCast *entry = casts; entry; entry = entry->next) {
        Class *interface_type = entry->type;
        fprintf(output, "static int %s(VoObject *object) {\n",
                emit_c_symbol("vo_cast_interface_", interface_type->name));
        for (Class *class_type = classes; class_type; class_type = class_type->next)
            if (!class_type->interface_type && implements_interface(class_type, interface_type))
                fprintf(output, "    if (object->type == &%s_type) return 1;\n",
                        emit_c_symbol("vo_class_", class_type->name));
        fputs("    return 0;\n}\n", output);
    }
}

int emit_c_prepare_generic_interface_dispatches(InterfaceImplementation **implementations) {
    int added = 0;
    for (Function *root = functions; root; root = root->next) {
        if (!root->abstract_method || !root->generic_origin || !root->owner ||
            !root->owner->interface_type)
            continue;
        for (Class *class_type = classes; class_type; class_type = class_type->next) {
            if (class_type->interface_type || class_type->abstract_class ||
                !implements_interface(class_type, root->owner) ||
                emit_c_interface_implementation(*implementations, root, class_type))
                continue;
            Function *template = find_method(class_type, root->name.text);
            if (!template || !template->generic_template) {
                locate(root->name);
                fail("missing generic implementation of interface method '%s'", root->name.text);
            }
            Expression call = {0};
            call.token = root->name;
            Function *method = specialize_method_call(&call, template, root->generic_arguments);
            specialize_functions();
            validate_late_generic_structs();
            validate_specialization_types();
            validate_late_generic_classes();
            if (!same_function_signature(root, method)) {
                locate(root->name);
                fail("specialization of '%s' must match its interface signature", root->name.text);
            }
            InterfaceImplementation *entry = allocate(sizeof(*entry));
            *entry = (InterfaceImplementation){root, method, class_type, *implementations};
            *implementations = entry;
            added = 1;
        }
    }
    return added;
}

