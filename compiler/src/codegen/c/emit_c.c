#include "compiler_internal.h"
#include "emit_c_callable.h"
#include "emit_c_class.h"
#include "emit_c_dispatch.h"
#include "emit_c_functions.h"
#include "emit_c_lowering.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_runtime.h"
#include "emit_c_statics.h"
#include "emit_c_struct.h"
#include "emit_c_types.h"

/* Inference can call the emitter through the existing compiler-wide API. */
static EmitCContext emitter;
Type emit_c_probe_value_type(Expression *input, Type expected) {
    return emit_c_lowering_probe_value_type(&emitter, input, expected);
}

static void emit_ios_application_callbacks(FILE *output) {
    static const struct {
        const char *function_name;
        const char *bridge_name;
    } callbacks[] = {
        {"application_did_become_active", "vo4_ios_application_did_become_active"},
        {"application_will_resign_active", "vo4_ios_application_will_resign_active"},
        {"application_did_enter_background", "vo4_ios_application_did_enter_background"},
        {"application_will_enter_foreground", "vo4_ios_application_will_enter_foreground"},
        {"application_will_terminate", "vo4_ios_application_will_terminate"}
    };
    fputs("\n#ifdef VO4_IOS_APP\n", output);
    for (size_t i = 0; i < sizeof(callbacks) / sizeof(callbacks[0]); ++i) {
        fprintf(output, "void %s(void) {\n", callbacks[i].bridge_name);
        for (Function *function = functions; function; function = function->next)
            if (!function->external && !function->owner && !function->struct_owner &&
                token_module(function->name) == entry_module &&
                equal(function->name.text, callbacks[i].function_name))
                fprintf(output, "    %s();\n", emit_c_function_name(function));
        fputs("}\n", output);
    }
    fputs("#endif\n", output);
}

static int library_export(Function *function) {
    return function->c_export &&
           (!entry_module || !entry_module->package ||
            (function->name.unit && function->name.unit->package == entry_module->package));
}

static int library_buffer_parameter(Binding *parameter) {
    return parameter->type == OBJECT && parameter->list_type == LIST_NATIVE_BUFFER;
}

static const char *library_scalar_type(Type type, int header) {
    return type == BOOL ? (header ? "vo4_bool" : "_Bool") : emit_c_type(type);
}

static const char *library_prefix(void) {
    const unsigned char *name = (const unsigned char *)(entry_module ? entry_module->name : "");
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

static const char *native_struct_field_type(Binding *field) {
    StructType *nested = struct_for_type(field->native_field_type);
    if (nested && nested->native_struct)
        return emit_c_format("struct %s", nested->name.text);
    return field->native_field_type == BOOL ? "_Bool" : emit_c_type(field->native_field_type);
}

static void emit_native_transfer_literal_checks(FILE *output, int guard) {
    unsigned index = 0;
    for (Function *function = functions; function; function = function->next)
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

static void emit_library_exports(FILE *output, FILE *header) {
    const char *prefix = library_prefix();
    if (header) {
        for (Function *function = functions; function; function = function->next) {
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
            for (Function *other = functions; other != function; other = other->next)
                if (library_export(other) && equal(function->name.text, other->name.text)) {
                    locate(function->name);
                    fail("duplicate C export '%s'", name);
                }
            for (Function *other = functions; other; other = other->next)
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
        fprintf(header, "#define %sABI_VERSION UINT32_C(0x00020000)\n"
                        "uint32_t %sabi_version(void);\n"
                        "vo4_status %scontext_create(vo4_context **result);\n"
                        "vo4_status %scontext_destroy(vo4_context *context);\n"
                        "vo4_status %slast_error(vo4_context *context, vo4_error *result);\n"
                        "vo4_status %slast_error_message(vo4_context *context, char *buffer, size_t capacity, size_t *required);\n"
                        "vo4_status %sbuffer_release(vo4_buffer *buffer);\n",
                        prefix, prefix, prefix, prefix, prefix, prefix, prefix);
        for (Function *function = functions; function; function = function->next) {
            if (!library_export(function))
                continue;
            fprintf(header, "vo4_status %s%s(vo4_context *context", prefix, function->name.text);
            unsigned index = 0;
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
                if (library_buffer_parameter(parameter))
                    fprintf(header, ", const unsigned char *argument_%u, size_t argument_%u_length, vo4_buffer *argument_%u_result",
                            index, index, index);
                else if (parameter->type == TEXT)
                    fprintf(header, ", const unsigned char *argument_%u, size_t argument_%u_length", index, index);
                else
                    fprintf(header, ", %s argument_%u", library_scalar_type(parameter->type, 1), index);
            if (function->type != VOID)
                fprintf(header, ", %s *result", function->type == TEXT ? "vo4_buffer" : library_scalar_type(function->type, 1));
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
          "    return UINT32_C(0x00020000);\n"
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
          "}\n", prefix, prefix, prefix, prefix, prefix, prefix);
    for (Function *function = functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        fprintf(output, "VO4_LIBRARY_EXPORT int32_t %s%s(VoLibraryContext *context",
                prefix, function->name.text);
        unsigned index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, ", const unsigned char *argument_%u, size_t argument_%u_length, VoLibraryBuffer *argument_%u_result",
                        index, index, index);
            else if (parameter->type == TEXT)
                fprintf(output, ", const unsigned char *argument_%u, size_t argument_%u_length", index, index);
            else
                fprintf(output, ", %s argument_%u", library_scalar_type(parameter->type, 0), index);
        if (function->type != VOID)
            fprintf(output, ", %s *result", function->type == TEXT ? "VoLibraryBuffer" : library_scalar_type(function->type, 0));
        fputs(") {\n", output);
        if (function->type != VOID)
            fputs("    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter)) {
                fprintf(output, "    if (!argument_%u_result || (!argument_%u && argument_%u_length) ||\n"
                                "        argument_%u_length > INT64_MAX) return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index);
                if (function->type != VOID)
                    fprintf(output, "    if ((void *)argument_%u_result == (void *)result) return VO4_LIBRARY_INVALID_ARGUMENT;\n", index);
                unsigned previous_index = 0;
                for (Binding *previous = function->parameters; previous != parameter; previous = previous->next, ++previous_index)
                    if (library_buffer_parameter(previous))
                        fprintf(output, "    if (argument_%u_result == argument_%u_result) return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                                index, previous_index);
            } else if (parameter->type == CHAR4)
            fprintf(output, "    if (!vo_char4_valid(argument_%u)) return VO4_LIBRARY_INVALID_ARGUMENT;\n", index);
            else if (parameter->type == TEXT)
                fprintf(output, "    if (!argument_%u && argument_%u_length) return VO4_LIBRARY_INVALID_ARGUMENT;\n"
                                "    size_t bad_%u;\n"
                                "    if (!vo_string_valid_utf8((VoString){(const char *)argument_%u, argument_%u_length, 0}, &bad_%u))\n"
                                "        return VO4_LIBRARY_INVALID_ARGUMENT;\n",
                        index, index, index, index, index, index);
        fputs("    int entered = vo_library_context_enter(context);\n"
              "    if (entered != VO4_LIBRARY_OK) return entered;\n"
              "    context->error = (VoLibraryError){0};\n"
              "    volatile int status = VO4_LIBRARY_OK;\n"
              "    jmp_buf fatal_boundary;\n"
              "    context->runtime.fatal_boundary = &fatal_boundary;\n"
              "    if (setjmp(fatal_boundary)) {\n"
              "        status = VO4_LIBRARY_FATAL;\n"
              "    } else {\n"
              "        VoExceptionFrame exception;\n"
              "        vo_exception_frame_push(&exception, NULL);\n"
              "        if (setjmp(exception.target)) {\n"
              "            vo_exception_frame_pop(&exception);\n"
              "            if (!vo_pending_exception) abort();\n"
              "            context->error = (VoLibraryError){vo_pending_exception->name, vo_pending_exception->path, vo_pending_exception->line};\n"
              "            vo_exception_record_drop(&vo_pending_exception);\n"
              "            status = VO4_LIBRARY_EXCEPTION;\n"
              "        } else {\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "            VoOwner owner_%u;\n"
                                "            VoNativeBuffer *buffer_%u = vo_native_buffer_new(&owner_%u, (int64_t)argument_%u_length);\n"
                                "            if (argument_%u_length) memcpy(buffer_%u->bytes, argument_%u, argument_%u_length);\n",
                        index, index, index, index, index, index, index, index);
            else if (parameter->type == TEXT)
                fprintf(output, "            VoString text_%u = {0};\n"
                                "            VoOwner owner_%u;\n"
                                "            vo_track_text(&owner_%u, &text_%u);\n"
                                "            vo_string_append(&text_%u, (VoString){(const char *)argument_%u, argument_%u_length, 0});\n",
                        index, index, index, index, index, index, index);
        if (function->type != VOID)
            fprintf(output, "            %s value = ", emit_c_type(function->type));
        else
            fputs("            ", output);
        fprintf(output, "%s(", emit_c_function_name(function));
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            fprintf(output, "%s%s_%u", index ? ", " : "",
                    library_buffer_parameter(parameter) ? "buffer" : parameter->type == TEXT ? "text" : "argument", index);
        fputs(");\n            vo_exception_frame_pop(&exception);\n", output);
        if (function->type == TEXT)
            fputs("            VoLibraryBuffer staged_result = {0};\n"
                  "            status = vo_library_buffer_copy(&staged_result, value.bytes, value.length);\n"
                  "            vo_string_release(&value);\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "            VoLibraryBuffer staged_%u = {0};\n"
                                "            if (status == VO4_LIBRARY_OK)\n"
                                "                status = vo_library_buffer_copy(&staged_%u, buffer_%u->bytes, buffer_%u->length);\n",
                        index, index, index, index);
        fputs("            vo_cleanup_to(NULL);\n", output);
        if (function->type == CHAR4)
            fputs("            if (status == VO4_LIBRARY_OK && !vo_char4_valid(value))\n"
                  "                status = VO4_LIBRARY_FAILED;\n", output);
        fputs("            if (status == VO4_LIBRARY_OK) {\n", output);
        if (function->type == TEXT)
            fputs("                *result = staged_result;\n", output);
        else if (function->type != VOID)
            fputs("                *result = value;\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "                *argument_%u_result = staged_%u;\n", index, index);
        fputs("            } else {\n", output);
        if (function->type == TEXT)
            fputs("                free(staged_result.data);\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (library_buffer_parameter(parameter))
                fprintf(output, "                free(staged_%u.data);\n", index);
        fputs("            }\n", output);
        fputs("        }\n"
              "    }\n"
              "    if (vo_owners || vo_exception_frames || vo_pending_exception ||\n"
              "        vo_catch_context || vo_pending_expirations) abort();\n"
              "    context->runtime.fatal_boundary = NULL;\n"
              "    vo_library_context_leave(context);\n"
              "    return status;\n"
              "}\n", output);
    }
    fputs("#endif\n", output);
}

void emit_program(FILE *destination, FILE *external_declarations, FILE *external_symbols, FILE *library_header) {
    EmitCContext *ctx = &emitter;
    /* Lowering can discover closure classes, callback adapters, and generic
       specializations; all are needed by the declaration section. */
    FILE *bodies;
    long body_size = 0;
    ctx->temporary_id = 0;
    ctx->callable_wrappers = NULL;
    ctx->interface_implementations = NULL;
    ctx->interface_casts = NULL;
    bodies = open_function_output();
    ctx->output = bodies;
    emit_c_lower_program_functions(ctx);
    int has_native_structs = 0;
    for (StructType *structure = structs; structure; structure = structure->next)
        if (structure->native_struct) {
            if (!external_declarations)
                fail("C structs require native header validation");
            if (!has_native_structs)
                fputs("#define VO4_NEEDS_NATIVE_STRUCT_HEADERS 1\n", external_declarations);
            has_native_structs = 1;
            fprintf(external_declarations, "struct %s;\n", structure->name.text);
        }
    for (Function *function = functions; function; function = function->next) {
        if (function->external && !external_declarations) {
            locate(function->name);
            fail("external functions are not available until C header and library validation is implemented");
        }
        if (function->external) {
            ctx->output = external_declarations;
            fputs("extern ", ctx->output);
            emit_c_signature(ctx->output, function);
            fputs(";\n", ctx->output);
            fprintf(external_symbols, "%s %u %d\n", function->name.text,
                    parameter_count(function), function->external_called);
        }
    }
    if (external_declarations)
        emit_native_transfer_literal_checks(external_declarations, 1);
    if (has_native_structs) {
        fputs("#ifdef VO4_NATIVE_STRUCT_CHECKS\n", external_declarations);
        for (StructType *structure = structs; structure; structure = structure->next) {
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
    ctx->output = bodies;
    body_size = ftell(bodies);
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    ctx->output = destination;
    fputs("#ifdef VO4_IOS_APP\n#define main vo4_program_main\n#endif\n", ctx->output);
    emit_c_runtime_prefix(ctx->output);
    emit_native_transfer_literal_checks(ctx->output, 0);
    fputs("#ifdef VO4_LIBRARY_RUNTIME\n#define VO4_INTERNAL static\n"
          "#else\n#define VO4_INTERNAL\n#endif\n", ctx->output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next)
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
    emit_c_runtime_after_types(ctx->output);
    if (has_native_structs)
        fputs("/* VO4_NATIVE_HEADER_INCLUDES */\n#ifndef VO4_NATIVE_HEADERS_INCLUDED\n"
              "#error C struct headers must be supplied by the Vo4 driver\n#endif\n", ctx->output);
    for (StructType *structure = struct_layouts; structure; structure = structure->layout_next) {
        emit_c_struct(ctx->output, structure);
        if (structure->exception_type)
            emit_c_exception_type(ctx->output, structure);
    }
    for (MapType *type = map_types; type; type = type->next)
        emit_c_map_type(ctx->output, &ctx->temporary_id, type);
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        emit_c_class(ctx->output, class_type);
    /* Lowering can discover more implementing specializations after a cast. */
    emit_c_interface_casts(ctx->output, ctx->interface_casts);
    emit_c_static_declarations(ctx);
    for (Function *function = functions; function; function = function->next) {
        if (function->builtin_file || function->builtin_console || function->builtin_process || function->abstract_method)
            continue;
        emit_c_signature(ctx->output, function);
        fputs(";\n", ctx->output);
    }
    for (Function *function = functions; function; function = function->next) {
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
    for (StructType *structure = structs; structure; structure = structure->next) {
        if (structure->constructor) {
            emit_c_signature(ctx->output, structure->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            if (method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = classes; class_type; class_type = class_type->next) {
        if (class_type->constructor) {
            emit_c_signature(ctx->output, class_type->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (method->abstract_method || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                emit_c_virtual_dispatch(ctx->output, ctx->interface_implementations, method);
    for (Function *function = functions; function; function = function->next)
        if (function->abstract_method && function->generic_origin && function->owner &&
            function->owner->interface_type)
            emit_c_virtual_dispatch(ctx->output, ctx->interface_implementations, function);
    emit_c_callable_wrappers(ctx->output, ctx->callable_wrappers);
    fputc('\n', ctx->output);
    if (fseek(bodies, 0, SEEK_SET))
        fail("could not read temporary C output");
    char buffer[8192];
    while (body_size) {
        size_t size = body_size > (long)sizeof(buffer) ? sizeof(buffer) : (size_t)body_size;
        if (fread(buffer, 1, size, bodies) != size || fwrite(buffer, 1, size, ctx->output) != size)
            fail("could not copy generated C function bodies");
        body_size -= (long)size;
    }
    emit_ios_application_callbacks(ctx->output);
    emit_library_exports(ctx->output, library_header);

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
}
