#include "compiler_internal.h"
#include "emit_c_callable.h"
#include "emit_c_class.h"
#include "emit_c_dispatch.h"
#include "emit_c_functions.h"
#include "emit_c_lowering.h"
#include "emit_c_map.h"
#include "emit_c_runtime.h"
#include "emit_c_statics.h"
#include "emit_c_struct.h"
#include "emit_c_types.h"

/* Inference can call the emitter through the existing compiler-wide API. */
static EmitCContext emitter;
Type emit_c_probe_value_type(Expression *input, Type expected) {
    return emit_c_lowering_probe_value_type(&emitter, input, expected);
}

void emit_program(FILE *destination, FILE *external_declarations, FILE *external_symbols) {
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

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
}
