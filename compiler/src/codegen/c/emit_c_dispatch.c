#include "emit_c_runtime.h"
#include "emit_c_dispatch.h"
#include "emit_c_lowering.h"
#include "emit_c_callable.h"
#include "emit_c_literals.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

int emit_c_direct_struct_receiver(Function *function) {
    return function->mutates_receiver || function == function->struct_owner->constructor;
}

int emit_c_is_entry(Function *function) {
    return !function->owner && !function->struct_owner &&
           equal(function->name.text, "main") &&
           token_module(function->name) == meo_context->entry_module;
}

const char *emit_c_entry_return(void) {
    return "    return meo_process_return_status();\n";
}

const char *emit_c_parameter_name(Binding *parameter) {
    const char *prefix = parameter->type == WEAK || emit_c_managed_value(parameter->type) ?
                         "meo_arg_" : "meo_v_";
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
        for (Function *other = meo_context->functions; other; other = other->next)
            if (other->external && equal(native_symbol(other), name)) {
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
                    emit_c_name("meo_inout_", parameter->name), emit_c_parameter_name(parameter));
}

/* Clang reports a conflicting prototype at the C header and points back to
   the identifier in our validation stream. Start the identifier on its own
   logical line so the C spelling of the return type cannot shift its byte
   column. Do not put these directives in generated application code. */
static void validation_location(FILE *output, Token name) {
    const SourceFile *file = name.range.file;
    if (!file || !file->path || name.line <= 0 || (size_t)name.line > file->line_count)
        return;
    fprintf(output, "\n#line %d ", name.line);
    emit_c_directive_path(output, file->path);
    fputc('\n', output);
    for (size_t i = file->lines[name.line - 1]; i < name.range.begin; ++i)
        fputc(' ', output);
}

static void named_signature(FILE *output, Function *function, const char *name, int inout, int validating) {
    if (emit_c_is_entry(function)) {
        fputs("#if defined(MEO_PROCESS_ARGV) && !defined(MEO_TASKS)\nint MEO_ENTRY(int meo_argc, char **meo_argv)\n"
                  "#else\nint MEO_ENTRY(void)\n#endif\n", output);
        return;
    }
    Type result = function->external ? function->external_result : function->type;
    StructType *result_struct = function->external ? struct_for_type(result) : NULL;
    const char *result_type = string_sink_result(function) || function->native_result_release.text ? "void" :
                              result_struct ? emit_c_native_record(result_struct) :
                              function->external && result == BOOL ? "_Bool" : emit_c_type(result);
    if (function->external_borrowed_result || function->external_owned_result || function->external_erased_result)
        fprintf(output, "%s%s *", (function->external_borrowed_result == 2 ||
                                    function->external_owned_result == 2 ||
                                    function->external_erased_result == 2) ? "const " : "",
                result_type);
    else
        fprintf(output, "%s ", result_type);
    if (validating)
        validation_location(output, function->name);
    fprintf(output, "%s(", name);
    if (string_sink_result(function)) {
        fputs("const struct meo_string_sink *meo_output", output);
        if (function->parameters) fputs(", ", output);
    } else if (function->native_result_release.text) {
        fputs("MeoOwner *meo_result_owner", output);
        if (function->owner && !function->static_method)
            fputs(", MeoWeakControl *meo_this_arg", output);
        if (function->parameters)
            fputs(", ", output);
    } else if (function->closure_invoke) {
        fputs(function->task_body ? "MeoObject *meo_closure_arg" : "MeoWeakControl *meo_closure_arg", output);
        if (function->parameters)
            fputs(", ", output);
    } else if (function->struct_owner && !function->static_method) {
        fprintf(output, "%s %smeo_struct_receiver",
                emit_c_type(function->struct_owner->type), emit_c_direct_struct_receiver(function) ? "*" : "");
        if (function->parameters)
            fputs(", ", output);
    } else if (function->owner && !function->static_method) {
        if (class_initializer(function))
            fprintf(output, "%s *meo_this_arg", emit_c_symbol("meo_class_", function->owner->name));
        else
            fputs("MeoWeakControl *meo_this_arg", output);
        if (function->parameters)
            fputs(", ", output);
    }
    else if (!function->parameters)
        fputs("void", output);
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next) {
        if (parameter->resource_mode) {
            fprintf(output, "MeoNativeResource *%s", emit_c_name("meo_arg_", parameter->name));
            if (parameter->next) fputs(", ", output);
            continue;
        }
        if (parameter->type == C_REPLY && parameter->reply_inputs) {
            fprintf(output, "int (*%s)(", emit_c_parameter_name(parameter));
            emit_c_reply_parameters(output, parameter, 0);
            fputs("), uint64_t", output);
            continue;
        }
        if (function->external && parameter->type == WEAK) {
            if (parameter->list_type) fputs("const uint64_t *, ", output);
            fprintf(output, "uint64_t %s, ", emit_c_parameter_name(parameter));
            continue;
        }
        if (parameter->type == C_REPLY) {
            fprintf(output, "int (*%s)(uint64_t, %s, %s *), uint64_t",
                    emit_c_parameter_name(parameter), emit_c_reply_abi(parameter->reply_input),
                    emit_c_reply_abi(parameter->reply_output));
            continue;
        }
        if (parameter->type == C_CALLBACK_INT64 || parameter->type == C_CALLBACK_DONE) {
            fprintf(output, parameter->type == C_CALLBACK_INT64 ?
                    "int (*%s)(void *, int64_t)%s" : "void (*%s)(void *)%s",
                    emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            continue;
        }
        if (function->external && parameter->type == TEXT) {
            fprintf(output, "struct meo_utf8_view %s%s", emit_c_parameter_name(parameter),
                    parameter->next ? ", " : "");
            continue;
        }
        if (parameter->native_string_depth) {
            if (parameter->native_string_depth < 0)
                fputs("const char *const *", output);
            else
                fprintf(output, "const struct meo_utf8_view_%d *", parameter->native_string_depth);
            fprintf(output, "%s%s", emit_c_parameter_name(parameter), parameter->next ? ", " : "");
            continue;
        }
        if (parameter->native_pointer || parameter->native_erased_pointer) {
            StructType *structure = struct_for_type(parameter->type);
            const char *type = structure ? emit_c_native_record(structure) :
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
        const char *type = native_struct ? emit_c_native_record(native_struct) :
                           parameter->type == OBJECT && parameter->list_type ? "MeoEmbeddedList *" :
                           parameter->runtime_type == RT_NATIVE_VIEW ? "const MeoReplyBytes *" :
                           parameter->type == OBJECT && parameter->runtime_type == RT_NATIVE_BUFFER ?
                           "MeoNativeBuffer *" : function->external && parameter->type == BOOL ?
                           "_Bool" : emit_c_type(parameter->type);
        fprintf(output, "%s %s%s", type,
                emit_c_parameter_name(parameter),
                parameter->next ? ", " : "");
    }
    if (inout)
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            if (parameter->library_struct_pointer == 2)
                fprintf(output, ", %s *%s", emit_c_type(parameter->type),
                        emit_c_name("meo_inout_", parameter->name));
    fputc(')', output);
}

/* A default method that forwards a nullable result with ?? throw reports
   the method token. Keep the ordinary entry point for function values. */
int emit_c_has_call_site(Function *fn) {
    Module *module = fn && fn->name.unit ? token_module(fn->name) : NULL;
    Statement *body = fn ? fn->body : NULL;
    return module && module->default_provider && fn->exported && !fn->owner &&
        !fn->struct_owner && fn->parameters && !fn->parameters->next &&
        fn->parameters->type == TEXT && body && !body->next && body->kind == RETURN &&
        body->value && body->value->coalesce_throw_line;
}

void emit_c_site_signature(FILE *output, Function *function) {
    fprintf(output, "MEO_INTERNAL %s %s_at(MeoString %s, const char *meo_call_path, int meo_call_line)",
            emit_c_type(function->type), emit_c_function_name(function),
            emit_c_parameter_name(function->parameters));
}

void emit_c_signature(FILE *output, Function *function) {
    if (!function->external && !emit_c_is_entry(function))
        fputs("MEO_INTERNAL ", output);
    named_signature(output, function, emit_c_function_name(function), 0, 0);
}

void emit_c_validation_declaration(FILE *output, Function *function) {
    fputs("extern ", output);
    named_signature(output, function, emit_c_function_name(function), 0, 1);
    fputs(";\n#line 1 \"<Meo native validation>\"\n", output);
}

void emit_c_inout_signature(FILE *output, Function *function) {
    fputs("MEO_INTERNAL ", output);
    named_signature(output, function, emit_c_inout_name(function), 1, 0);
}

void emit_c_virtual_dispatch(FILE *output, Function *root) {
    const char *arguments = "meo_this_arg";
    for (Binding *parameter = root->parameters; parameter; parameter = parameter->next)
        arguments = emit_c_format("%s, %s", arguments,
                           emit_c_parameter_name(parameter));
    fputs("MEO_INTERNAL ", output);
    named_signature(output, root, emit_c_dispatch_name(root), 0, 0);
    fputs(" {\n"
          "    MeoObject *receiver = meo_weak_target(meo_this_arg);\n"
          "    if (!receiver) abort();\n"
          "    for (const MeoTypeInfo *type = receiver->type; type; type = type->base_type) {\n", output);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        Function *method = method_at_arity(class_type, root->name.text, parameter_count(root));
        if (!method || method->static_method || method->abstract_method || class_type->interface_type)
            continue;
        if (root->generic_origin || root->owner->interface_type) {
            if (class_type->abstract_class || !reference_assignable(class_type, root->owner))
                continue;
            if (root->generic_origin) {
                method = generic_implementation(root, class_type);
                if (!method)
                    fail("missing generic dispatch specialization for '%s'", root->name.text);
            }
        } else if (method->owner != class_type || method->virtual_root != root) {
            continue;
        }
        emit_c_note_dispatch_target(root, method);
        emit_c_edge(root, method);
        fprintf(output, "        if (type == &%s_type) {\n",
                emit_c_symbol("meo_class_", class_type->name));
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
    const char *check = emit_c_format("meo_type_match_%u", (unsigned)++(*temporary_id));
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
                emit_c_symbol("meo_cast_interface_", matched->name), target);
    } else {
        const char *type = emit_c_format("meo_type_info_%u", (unsigned)++(*temporary_id));
        fprintf(output, "    uint8_t %s = 0;\n"
                        "    for (const MeoTypeInfo *%s = %s ? %s->type : NULL; %s; %s = %s->base_type)\n"
                        "        if (%s == &%s_type) %s = 1;\n",
                check, type, target, target, type, type, type,
                type, emit_c_symbol("meo_class_", matched->name), check);
    }
    return check;
}

void emit_c_interface_casts(FILE *output, InterfaceCast *casts) {
    for (InterfaceCast *entry = casts; entry; entry = entry->next) {
        Class *interface_type = entry->type;
        fprintf(output, "static int %s(MeoObject *object) {\n",
                emit_c_symbol("meo_cast_interface_", interface_type->name));
        for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
            if (!class_type->interface_type && implements_interface(class_type, interface_type))
                fprintf(output, "    if (object->type == &%s_type) return 1;\n",
                        emit_c_symbol("meo_class_", class_type->name));
        fputs("    return 0;\n}\n", output);
    }
}
