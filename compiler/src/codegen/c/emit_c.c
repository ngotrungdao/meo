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

static int library_export(Function *function) {
    return function->c_export &&
           (!entry_module || !entry_module->package ||
            (function->name.unit && function->name.unit->package == entry_module->package));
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
                 equal(function->name.text, emit_c_format("%scontext_destroy", prefix)))) {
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
        fputs("#include <stdint.h>\n"
              "#ifndef VO4_C_ABI_TYPES_DEFINED\n"
              "#define VO4_C_ABI_TYPES_DEFINED\n"
              "typedef struct VoLibraryContext vo4_context;\n"
              "typedef int32_t vo4_status;\n"
              "enum { VO4_OK, VO4_INVALID_ARGUMENT, VO4_BUSY, VO4_REENTRANT,\n"
              "       VO4_FAILED, VO4_PLATFORM_ERROR, VO4_EXCEPTION, VO4_FATAL };\n"
              "#endif\n"
              "#ifdef __cplusplus\nextern \"C\" {\n#endif\n", header);
        fprintf(header, "vo4_status %scontext_create(vo4_context **result);\n"
                        "vo4_status %scontext_destroy(vo4_context *context);\n", prefix, prefix);
        for (Function *function = functions; function; function = function->next) {
            if (!library_export(function))
                continue;
            fprintf(header, "vo4_status %s%s(vo4_context *context", prefix, function->name.text);
            unsigned index = 0;
            for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
                fprintf(header, ", %s argument_%u", emit_c_type(parameter->type), index++);
            if (function->type != VOID)
                fprintf(header, ", %s *result", emit_c_type(function->type));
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
    fprintf(output, "VO4_LIBRARY_EXPORT int32_t %scontext_create(VoLibraryContext **result) {\n"
          "    return vo_library_context_create(result);\n"
          "}\n"
          "VO4_LIBRARY_EXPORT int32_t %scontext_destroy(VoLibraryContext *context) {\n"
          "    return vo_library_context_destroy(context);\n"
          "}\n", prefix, prefix);
    for (Function *function = functions; function; function = function->next) {
        if (!library_export(function))
            continue;
        fprintf(output, "VO4_LIBRARY_EXPORT int32_t %s%s(VoLibraryContext *context",
                prefix, function->name.text);
        unsigned index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
            fprintf(output, ", %s argument_%u", emit_c_type(parameter->type), index++);
        if (function->type != VOID)
            fprintf(output, ", %s *result", emit_c_type(function->type));
        fputs(") {\n", output);
        if (function->type != VOID)
            fputs("    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;\n", output);
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            if (parameter->type == BOOL)
                fprintf(output, "    if (argument_%u > 1) return VO4_LIBRARY_INVALID_ARGUMENT;\n", index);
        fputs("    int entered = vo_library_context_enter(context);\n"
              "    if (entered != VO4_LIBRARY_OK) return entered;\n"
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
              "            vo_exception_record_drop(&vo_pending_exception);\n"
              "            status = VO4_LIBRARY_EXCEPTION;\n"
              "        } else {\n", output);
        if (function->type != VOID)
            fprintf(output, "            %s value = ", emit_c_type(function->type));
        else
            fputs("            ", output);
        fprintf(output, "%s(", emit_c_function_name(function));
        index = 0;
        for (Binding *parameter = function->parameters; parameter; parameter = parameter->next, ++index)
            fprintf(output, "%sargument_%u", index ? ", " : "", index);
        fputs(");\n            vo_exception_frame_pop(&exception);\n", output);
        if (function->type != VOID)
            fputs("            *result = value;\n", output);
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
    if (external_declarations && (fflush(external_declarations) || ferror(external_declarations) ||
                                  fflush(external_symbols) || ferror(external_symbols)))
        fail("could not write external declarations");
    ctx->output = bodies;
    body_size = ftell(bodies);
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    ctx->output = destination;
    emit_c_runtime_prefix(ctx->output);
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
    fputc('\n', ctx->output);
    emit_c_runtime_after_types(ctx->output);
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
    emit_library_exports(ctx->output, library_header);

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
}
