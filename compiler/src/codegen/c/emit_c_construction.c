#include "emit_c_lowering.h"
#include "emit_c_names.h"
#include "emit_c_types.h"

/* Arguments have already been checked and lowered. Native struct borrows are
   restricted to locals, so these refer to the same storage used by the call.
   Check every mutable parameter, even when several parameters alias. */
void emit_c_validate_native_borrows(EmitCContext *ctx, Expression *argument, Function *function) {
    int needs_check = 0;
    for (Binding *parameter = function->parameters; parameter; parameter = parameter->next)
        if (parameter->native_pointer == 2) {
            StructType *structure = struct_for_type(parameter->type);
            for (Binding *field = structure->fields; field; field = field->next)
                if (field->type == CHAR4)
                    needs_check = 1;
        }
    if (!needs_check)
        return;
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    for (unsigned order = 0; order < count; ++order) {
        Binding *parameter = bound[order].parameter;
        if (parameter->native_pointer != 2)
            continue;
        StructType *structure = struct_for_type(parameter->type);
        const char *local = emit_c_name("vo_v_", bound[order].input->token.text);
        for (Binding *field = structure->fields; field; field = field->next)
            if (field->type == CHAR4)
                fprintf(ctx->output, "    (void)vo_native_char4_result(%s.%s);\n",
                        local, emit_c_field_name(field));
    }
}

const char *emit_c_lowering_arguments(EmitCContext *ctx, Expression *argument, Function *function, const char *arguments) {
    unsigned count = parameter_count(function);
    CallArgument *bound = emit_c_bind_call_arguments(argument, function, count);
    const char **values = allocate(count * sizeof(*values));
    for (unsigned order = 0; order < count; order++) {
        Binding *parameter = bound[order].parameter;
        Expression *input = bound[order].input;
        Value value;
        if (parameter->native_pointer) {
            Binding *local = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!local || local->type != parameter->type || local->exception_value ||
                equal(local->name, "this"))
                fail("C struct pointer argument requires a matching non-null local");
            values[bound[order].index] = emit_c_format("&%s", emit_c_name("vo_v_", local->name));
            continue;
        } else if (parameter->type == CSTRING) {
            Value source = emit_c_lowering_expect(ctx, input, TEXT);
            Value copy = emit_c_lowering_text_temporary(ctx, emit_c_format("vo_native_cstring(%s)", source.code), NULL);
            values[bound[order].index] = emit_c_format("%s.bytes", copy.code);
            continue;
        } else if ((parameter->type == OBJECT && parameter->list_type == LIST_NATIVE_BUFFER) ||
                   parameter->type == NATIVE_BUFFER_ARG || parameter->type == NATIVE_CONST_BUFFER_ARG) {
            Binding *buffer = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!buffer || buffer->type != OBJECT || buffer->list_type != LIST_NATIVE_BUFFER)
                fail("%s argument requires a strong NativeBuffer local", type_name(parameter->type));
            values[bound[order].index] = parameter->type == OBJECT ?
                emit_c_name("vo_v_", buffer->name) :
                emit_c_format("%s->bytes", emit_c_name("vo_v_", buffer->name));
            continue;
        } else if (parameter->type == NATIVE_RESOURCE_ARG) {
            Binding *resource = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!resource || resource->type != OBJECT || resource->list_type != LIST_NATIVE_RESOURCE)
                fail("nativeresource argument requires a strong NativeResource local");
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_native_resource_borrow(%s)", emit_c_name("vo_v_", resource->name)),
                                      NATIVE_PTR});
        } else if (parameter->type == C_INT) {
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, INTEGER));
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("vo_native_int_arg(%s)", source.code), C_INT});
        } else if (parameter->type == C_SIZE_T) {
            /* Preserve checked signed int64 arguments, while context-typing
               untyped nonnegative expressions as the ordinary uint64 value. */
            Type inferred = hint(input);
            int signed_input = inferred == INTEGER || (!inferred && input->kind == NEGATE);
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input,
                                                       signed_input ? INTEGER : TYPE_UINT64));
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)",
                signed_input ? "vo_native_size_signed_arg" : "vo_native_size_arg", source.code), C_SIZE_T});
        } else if (parameter->type == C_LONG || parameter->type == C_PTRDIFF_T ||
                   parameter->type == C_INTPTR_T || parameter->type == C_CHAR ||
                   parameter->type == C_SIGNED_CHAR || parameter->type == C_SHORT ||
                   parameter->type == C_LONG_LONG || parameter->type == C_INTMAX_T) {
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input, INTEGER));
            const char *helper = parameter->type == C_LONG ? "vo_native_long_arg" :
                                 parameter->type == C_PTRDIFF_T ? "vo_native_ptrdiff_arg" :
                                 parameter->type == C_INTPTR_T ? "vo_native_intptr_arg" :
                                 parameter->type == C_CHAR ? "vo_native_char_arg" :
                                 parameter->type == C_SIGNED_CHAR ? "vo_native_schar_arg" :
                                 parameter->type == C_SHORT ? "vo_native_short_arg" :
                                 parameter->type == C_INTMAX_T ? "vo_native_intmax_arg" : "vo_native_llong_arg";
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", helper, source.code),
                                                            parameter->type});
        } else if (parameter->type == C_UNSIGNED_LONG || parameter->type == C_UINTPTR_T ||
                   parameter->type == C_UNSIGNED_CHAR || parameter->type == C_UNSIGNED_SHORT ||
                   parameter->type == C_UNSIGNED_INT || parameter->type == C_UNSIGNED_LONG_LONG ||
                   parameter->type == C_UINTMAX_T) {
            Type inferred = hint(input);
            int signed_input = inferred == INTEGER || (!inferred && input->kind == NEGATE);
            Value source = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, input,
                                                       signed_input ? INTEGER : TYPE_UINT64));
            const char *helper = parameter->type == C_UNSIGNED_LONG ? "vo_native_ulong_arg" :
                                 parameter->type == C_UINTPTR_T ? "vo_native_uintptr_arg" :
                                 parameter->type == C_UNSIGNED_CHAR ? "vo_native_uchar_arg" :
                                 parameter->type == C_UNSIGNED_SHORT ? "vo_native_ushort_arg" :
                                 parameter->type == C_UNSIGNED_INT ? "vo_native_uint_arg" :
                                 parameter->type == C_UINTMAX_T ? "vo_native_uintmax_arg" : "vo_native_ullong_arg";
            const char *signed_helper = parameter->type == C_UNSIGNED_LONG ? "vo_native_ulong_signed_arg" :
                                        parameter->type == C_UINTPTR_T ? "vo_native_uintptr_signed_arg" :
                                        parameter->type == C_UNSIGNED_CHAR ? "vo_native_uchar_signed_arg" :
                                        parameter->type == C_UNSIGNED_SHORT ? "vo_native_ushort_signed_arg" :
                                        parameter->type == C_UNSIGNED_INT ? "vo_native_uint_signed_arg" :
                                        parameter->type == C_UINTMAX_T ? "vo_native_uintmax_signed_arg" :
                                        "vo_native_ullong_signed_arg";
            const char *checked = signed_input ? signed_helper : helper;
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", checked, source.code),
                                                            parameter->type});
        } else if (parameter->type == WEAK) {
            const char *handle = emit_c_lowering_acquire_weak(ctx, input, parameter->class_type,
                                              parameter->list_type);
            value = emit_c_lowering_temporary(ctx, (Value){handle, WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
        } else {
            Value expected = emit_c_lowering_expect(ctx, input, parameter->type);
            value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(expected, parameter->type, 0), parameter->type});
        }
        values[bound[order].index] = value.code;
    }
    for (unsigned index = 0; index < count; index++)
        arguments = emit_c_format("%s%s%s", arguments, *arguments ? ", " : "", values[index]);
    return arguments;
}

const char *emit_c_lowering_constructor_arguments(EmitCContext *ctx, Class *class_type, int list, Expression *argument) {
    if (!list && class_type->constructor)
        return emit_c_lowering_arguments(ctx, argument, class_type->constructor, "");
    if (argument)
        fail("this constructor expects no arguments");
    return "";
}

void emit_c_lowering_call_constructor(EmitCContext *ctx, Class *class_type, const char *object, const char *arguments) {
    fprintf(ctx->output, "    %s(%s%s%s);\n", emit_c_function_name(class_type->constructor), object,
            *arguments ? ", " : "", arguments);
}

void emit_c_lowering_class_field_defaults(EmitCContext *ctx, Class *class_type, const char *object) {
    if (class_type->base)
        emit_c_lowering_class_field_defaults(ctx, class_type->base, emit_c_format("(&%s->base)", object));
    for (Binding *field = class_type->fields; field; field = field->next) {
        const char *value = emit_c_value_default(field->type);
        if (value)
            fprintf(ctx->output, "    %s->%s = %s;\n", object,
                    emit_c_name("vo_field_", field->name), value);
    }
}

const char *emit_c_lowering_stage_object(EmitCContext *ctx, Class *class_type, const char **entry) {
    const char *type = emit_c_symbol("vo_class_", class_type->name);
    const char *object = emit_c_format("vo_constructed_%d", ++ctx->temporary_id);
    *entry = emit_c_format("vo_staged_owner_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    VoOwner %s;\n    %s *%s = vo_new_owner(&%s, &%s_type);\n",
            *entry, type, object, *entry, type);
    emit_c_lowering_class_field_defaults(ctx, class_type, object);
    return object;
}

