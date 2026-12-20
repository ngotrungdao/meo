#include "emit_c_assignment.h"
#include "emit_c_closure.h"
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
        if (list->list_type >= LIST_EMBED && list->list_type < LIST_WEAK)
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
        if (binding->type == OBJECT && binding->list_type == LIST_NATIVE_RESOURCE &&
            s->value->kind == TRANSFER) {
            Expression *input = s->value->left;
            Binding *from = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!from || from->type != OBJECT || from->list_type != LIST_NATIVE_RESOURCE)
                fail("NativeResource reassignment requires transfer of a strong NativeResource local");
            if (from == binding)
                fail("cannot transfer a NativeResource to itself");
            if (from->native_resource_release != binding->native_resource_release)
                fail("NativeResource release contracts do not match");
            emit_c_note_native(ctx, binding->native_resource_release);
            const char *src = emit_c_name("vo_owner_", from->name);
            const char *dst = emit_c_name("vo_owner_", binding->name);
            fprintf(ctx->output, "    vo_native_resource_replace_local(&%s, &%s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    src, dst, emit_c_name("vo_v_", from->name), src,
                    emit_c_name("vo_v_", binding->name), dst);
            return;
        }
        if (binding->type == OBJECT)
            fail("cannot reassign strong owner '%s'", s->token.text);
        if (binding->exception_value)
            fail("exception values are immutable");
        slot = emit_c_name("vo_v_", binding->name);
    }
    if (binding->native_resource_contract.text) {
        const char *parent, *field_slot;
        Binding *field = emit_c_resource_field(ctx, destination, &parent, &field_slot);
        Expression *source = s->value;
        Expression *input = source && source->kind == TRANSFER ? source->left : NULL;
        Function *closer = field->native_resource_release;
        const char *source_parent = NULL, *source_slot = NULL, *source_owner = NULL;
        const char *resource = NULL;
        if (input && input->kind == FIELD) {
            Binding *from = emit_c_resource_field(ctx, input, &source_parent, &source_slot);
            if (from->native_resource_release != closer)
                fail("NativeResource release contracts do not match");
            fprintf(ctx->output, "    if (&%s == &%s) { fputs(\"VO4 overlapping native resource move\\n\", stderr); vo_cleanup_and_exit(); }\n",
                    field_slot, source_slot);
            resource = emit_c_format("((VoNativeResource *)%s)", source_slot);
        } else if (!input || input->kind != CALL) {
            Binding *local = input && input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
                fail("NativeResource field assignment requires transfer of a strong local");
            if (local->native_resource_release != closer)
                fail("NativeResource release contracts do not match");
            source_owner = emit_c_name("vo_owner_", local->name);
            resource = emit_c_name("vo_v_", local->name);
        }

        /* Validate the source before allocating. Keep the old field linked
           until the replacement has been acquired into a registered root. */
        if (resource)
            fprintf(ctx->output, "    (void)vo_native_resource_borrow(%s);\n", resource);
        const char *temporary = emit_c_format("vo_field_move_owner_%d", ++ctx->temporary_id);
        const char *callback = emit_c_resource_callback(closer);
        int status = closer->parameters->native_release_nonzero;
        fprintf(ctx->output, "    VoOwner %s;\n"
                "    (void)vo_native_resource_new_status(&%s, %s, %s);\n",
                temporary, temporary, status ? "NULL" : callback, status ? callback : "NULL");
        if (source_slot)
            fprintf(ctx->output, "    vo_native_resource_take_field((VoObject *)%s, &%s, &%s);\n",
                    source_parent, source_slot, temporary);
        else if (source_owner)
            fprintf(ctx->output, "    vo_native_resource_move_local(&%s, &%s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    source_owner, temporary, resource, source_owner);
        else
            emit_c_resource_call(ctx, input, find_function_call(input), closer, temporary);
        fprintf(ctx->output, "    vo_native_resource_commit_field((VoObject *)%s, &%s, &%s);\n",
                parent, field_slot, temporary);
        ctx->this_live = 0;
        return;
    }
    if (binding->type == EMBEDDED) {
        Expression *source = s->value;
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        Class *class_type = binding->class_type;
        if (class_type && class_type->task_result && !emit_c_is_null(source)) {
            if (!binding->declaring_class)
                fail("embedded tasks require a class owner");
            if (held)
                fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
            const char *child = emit_c_format("vo_task_child_%d", ++ctx->temporary_id);
            const char *entry = emit_c_launch_task(ctx, source, class_type, child);
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n"
                                 "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
                    entry, held ? target : strong_receiver, slot, child);
            if (held)
                fputs("    }\n    vo_release_owner();\n", ctx->output);
            ctx->this_live = 0;
            return;
        }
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
        } else if (!binding->declaring_class) {
            const char *owner;
            emit_c_stage_child(ctx, class_type, binding->list_type, &owner);
            fprintf(ctx->output, "    vo_embedded_clear(&%s);\n"
                                 "    %s = %s.object;\n    vo_disarm_owner(&%s);\n",
                    slot, slot, owner, owner);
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
                    emit_c_child_symbol(binding->class_type, binding->list_type));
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

