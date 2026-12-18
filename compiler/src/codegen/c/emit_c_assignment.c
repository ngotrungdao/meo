#include "emit_c_assignment.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

void emit_c_assignment(EmitCContext *ctx, Statement *s) {
    Expression *destination = s->destination;
    Binding *binding;
    const char *slot;
    const char *held = NULL;
    const char *target = NULL;
    const char *strong_receiver = NULL;
    if (destination->kind == INDEX) {
        Binding *list = resolve_list_receiver(destination);
        if (list->list_type == LIST_NATIVE_VIEW) {
            if (list->native_resource_const)
                fail("cannot write through a read-only NativeView");
            const char *view = emit_c_name("vo_v_", list->name);
            Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, destination->right, INTEGER));
            fprintf(ctx->output, "    (void)vo_native_view_check(%s, %s, 1);\n", view, index.code);
            Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, INTEGER));
            fprintf(ctx->output, "    vo_native_view_set(%s, %s, %s);\n", view, index.code, value.code);
            return;
        }
        if (list->list_type == LIST_NATIVE_BUFFER) {
            const char *buffer = emit_c_name("vo_v_", destination->left->token.text);
            Value index = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, destination->right, INTEGER));
            fprintf(ctx->output, "    vo_native_buffer_check(%s, %s);\n", buffer, index.code);
            Value value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, INTEGER));
            fprintf(ctx->output, "    vo_native_buffer_set(%s, %s, %s);\n", buffer, index.code, value.code);
            return;
        }
        if (list->list_type < 0) {
            emit_c_lowering_map_operation(ctx, destination, list, s->value);
            return;
        }
        if (list->list_type == LIST_EMBED)
            fail("embedded list elements cannot be assigned");
        emit_c_lowering_stored_list(ctx, destination, list, s->value);
        return;
    }
    if (destination->kind == FIELD) {
        binding = resolve_field(destination);
        if (binding->static_member && binding->type == OBJECT)
            fail("cannot reassign static strong property '%s'", binding->name);
        if (!binding->declaring_class) {
            StructType *structure = struct_for_type(hint(destination->left));
            if (structure && structure->exception_type)
                fail("exception fields are immutable");
            slot = emit_c_lowering_struct_place(ctx, destination, 0);
        } else if (destination->weak_access) {
            Binding *receiver = object_binding(destination->left);
            const char *handle = emit_c_lowering_acquire_weak(ctx, destination->left, receiver->class_type,
                                              receiver->list_type);
            held = emit_c_lowering_temporary(ctx, (Value){handle, WEAK}).code;
            emit_c_lowering_track_weak(ctx, held);
            fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
            target = emit_c_format("vo_target_%d", ++ctx->temporary_id);
            slot = emit_c_lowering_field_code(destination, target);
        } else {
            const char *receiver = emit_c_name("vo_v_", destination->left->token.text);
            strong_receiver = emit_c_format("(VoObject *)%s", receiver);
            slot = emit_c_lowering_field_code(destination, receiver);
        }
    } else {
        binding = find_local(s->token.text);
        if (!binding)
            fail("unknown variable '%s'", s->token.text);
        if (equal(binding->name, "this"))
            fail("cannot reassign 'this'");
        if (binding->type == OBJECT)
            fail("cannot reassign strong owner '%s'", s->token.text);
        if (binding->exception_value)
            fail("exception values are immutable");
        slot = emit_c_name("vo_v_", binding->name);
    }
    if (binding->type == EMBEDDED) {
        Expression *source = s->value;
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Class *class_type = binding->class_type;
        if (!emit_c_is_null(source) && (source->kind != NEW_OBJECT ||
            source->list_type != binding->list_type ||
            reference_class(source->token, source->list_type) != binding->class_type))
            fail("embedded field '%s' requires new %s() or null", binding->name,
                 emit_c_lowering_reference_type_name(class_type, binding->list_type));
        const char *arguments = emit_c_is_null(source) ? "" :
                                emit_c_lowering_constructor_arguments(ctx, class_type, binding->list_type, source->arguments);
        if (!emit_c_is_null(source) && !binding->list_type)
            require_concrete(class_type);
        if (held) {
            fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
            fprintf(ctx->output, "    if (%s) {\n", target);
        }
        if (emit_c_is_null(source)) {
            fprintf(ctx->output, "    vo_embedded_clear(&%s);\n", slot);
        } else if (!binding->list_type && class_type->constructor) {
            const char *entry, *object = emit_c_lowering_stage_object(ctx, class_type, &entry);
            emit_c_lowering_call_constructor(ctx, class_type, object, arguments);
            if (held) {
                fprintf(ctx->output, "    %s = vo_weak_target(%s);\n", target, held);
                fprintf(ctx->output, "    if (%s) {\n", target);
            }
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", entry);
            fprintf(ctx->output, "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
                    held ? target : strong_receiver, slot, object);
            if (held)
                fputs("    } else vo_release_owner();\n", ctx->output);
        } else if (binding->list_type < 0) {
            fprintf(ctx->output, "    vo_map_require(vo_map_create_field(%s, &%s, &vo_map_type_%d));\n",
                    held ? target : strong_receiver, slot, -binding->list_type);
        } else if (binding->list_type >= LIST_WEAK) {
            fprintf(ctx->output, "    vo_require_list(vo_list_create_stored(%s, &%s, %s));\n",
                    held ? target : strong_receiver, slot, emit_c_lowering_list_storage_arguments(binding->list_type));
        } else {
            fprintf(ctx->output, "    %s(%s(%s, &%s, &%s_type));\n",
                    binding->list_type ? "vo_require_list" : "vo_require_embedded",
                    binding->list_type ? "vo_list_create_field" : "vo_embedded_create",
                    held ? target : strong_receiver, slot,
                    emit_c_symbol("vo_class_", binding->class_type->name));
        }
        if (held)
            fputs("    }\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, boundary);
        if (held)
            fputs("    }\n    vo_release_owner();\n", ctx->output);
        ctx->this_live = 0;
        return;
    }
    const char *boundary = emit_c_lowering_cleanup_mark(ctx);
    int native_integer_field = binding->native_field_type >= C_INT &&
                               binding->native_field_type <= C_UINTMAX_T;
    int unsigned_native = native_integer_field &&
                          emit_c_native_field_unsigned(binding->native_field_type);
    Type inferred = unsigned_native ? hint(s->value) : INVALID;
    int signed_value = unsigned_native &&
                       (inferred == INTEGER || (!inferred && s->value->kind == NEGATE));
    Type expected = signed_value ? INTEGER : binding->type;
    Value value;
    if (binding->type == WEAK)
        value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, s->value, binding->class_type, binding->list_type), WEAK});
    else if (emit_c_managed_value(binding->type))
        value = emit_c_lowering_expect(ctx, s->value, binding->type);
    else
        value = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, s->value, expected));
    if (held) {
        fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
        fprintf(ctx->output, "    if (%s) {\n", target);
    }
    if (binding->type == WEAK)
        fprintf(ctx->output, "    vo_weak_replace(&%s, %s);\n", slot, value.code);
    else if (base_value_type(binding->type) == TEXT) {
        fprintf(ctx->output, "    vo_string_replace(&%s, %s);\n", emit_c_text_slot(slot, binding->type),
                emit_c_lowering_take_text(value));
        if (binding->type == NULL_TEXT)
            fprintf(ctx->output, "    (%s).present = %s;\n", slot, value.present ? value.present : "1");
    }
    else if (emit_c_managed_struct(binding->type)) {
        /* Fully stage the replacement before dropping the old value. */
        Value staged = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_storage_code(value, binding->type, 1), binding->type});
        emit_c_drop_storage(ctx->output, slot, binding->type);
        fprintf(ctx->output, "    %s = %s;\n", slot, staged.code);
    } else {
        const char *code = emit_c_lowering_storage_code(value, binding->type, 1);
        if (native_integer_field)
            code = emit_c_native_field_write(binding->native_field_type, code, signed_value);
        else if (binding->native_field_type == CSTRING)
            code = emit_c_format("(const char *)(%s)", code);
        fprintf(ctx->output, "    %s = %s;\n", slot,
                code);
    }
    if (held) {
        fputs("    }", ctx->output);
        if (binding->type == WEAK)
            fprintf(ctx->output, " else vo_weak_release(%s);", value.code);
        fputc('\n', ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    if (held)
        fputs("    }\n    vo_release_owner();\n", ctx->output);
}

