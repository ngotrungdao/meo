#include "emit_c_assignment.h"
#include "emit_c_closure.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

/* A strong closure has callable value storage, but its environment is a
   permanent root. Direct invocation relies on that root staying bound. */
static void require_reassignable(Binding *binding) {
    if (binding->type != OBJECT && !binding->closure_owner)
        return;
    if (binding->static_member)
        fail("cannot reassign static strong property '%s'", binding->name);
    fail("cannot reassign strong owner '%s'", binding->name);
}

/* Keep a call result registered independently until the callee and its
   finally blocks succeed. A skipped weak call leaves the staging root closed. */
static const char *stage_resource_result(EmitCContext *ctx, Expression *call, Function *release) {
    const char *owner = emit_c_format("vo_move_result_%d", ++ctx->temporary_id);
    const char *callback = emit_c_resource_callback(release);
    int status = release->parameters->native_release_nonzero;
    fprintf(ctx->output, "    VoOwner %s;\n"
            "    (void)vo_native_resource_new_status(&%s, %s, %s);\n",
            owner, owner, status ? "NULL" : callback, status ? callback : "NULL");
    emit_c_resource_call(ctx, call, emit_c_resource_callee(call), release, owner);
    if (call->weak_access)
        fprintf(ctx->output, "    if (((VoNativeResource *)%s.object)->handle)\n", owner);
    return owner;
}

void emit_c_assignment(EmitCContext *ctx, Statement *s) {
    Expression *destination = s->destination;
    Binding *binding;
    const char *slot;
    const char *held = NULL;
    const char *target = NULL;
    const char *strong_receiver = NULL;
    if (s->assign_if_absent && destination->kind == INDEX)
        fail("conditional assignment requires a nullable variable or field");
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
        require_reassignable(binding);
        if (binding->native_resource_contract.text) {
            slot = NULL; /* Resource moves stage their own receiver below. */
        } else if (binding->static_member) {
            slot = emit_c_static_place(ctx, destination, binding);
        } else if (!binding->declaring_class) {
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
            const char *receiver = emit_c_lowering_strong_field_receiver(ctx, destination->left);
            strong_receiver = emit_c_format("(VoObject *)%s", receiver);
            slot = emit_c_lowering_field_code(destination, receiver);
        }
    } else {
        binding = find_local(s->token.text);
        if (!binding)
            fail("unknown variable '%s'", s->token.text);
        if (equal(binding->name, "this"))
            fail("cannot reassign 'this'");
        if (resource_borrowed(binding)) fail("cannot replace a weak resource parameter");
        if (s->assign_if_absent && binding->type == OBJECT)
            fail("conditional assignment cannot replace a strong owner");
        if (binding->type == OBJECT && binding->list_type == LIST_NATIVE_RESOURCE &&
            s->value->kind == TRANSFER) {
            Expression *input = s->value->left;
            const char *dst = emit_c_name("vo_owner_", binding->name);
            if (input->kind == FIELD || input->kind == CALL || input->kind == METHOD) {
                const char *boundary = emit_c_lowering_cleanup_mark(ctx);
                Function *release = binding->native_resource_release;
                emit_c_note_native(ctx, release);
                if (input->kind == FIELD) {
                    const char *parent, *field_slot;
                    Binding *field = emit_c_resource_field(ctx, input, &parent, &field_slot);
                    emit_c_require_transferable_field(field);
                    if (field->native_resource_release != release)
                        fail("NativeResource release contracts do not match");
                    fprintf(ctx->output, "    vo_native_resource_take_field((VoObject *)%s, &%s, &%s);\n",
                            parent, field_slot, dst);
                } else {
                    const char *result = stage_resource_result(ctx, input, release);
                    fprintf(ctx->output, "    vo_native_resource_move_local(&%s, &%s);\n", result, dst);
                }
                fprintf(ctx->output, "    %s = (VoNativeResource *)%s.object;\n",
                        emit_c_name("vo_v_", binding->name), dst);
                emit_c_lowering_cleanup_to(ctx, boundary);
                current_this_live = 0;
                return;
            }
            Binding *from = input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (resource_borrowed(from)) fail("cannot transfer a weak resource parameter");
            if (!from || from->type != OBJECT || from->list_type != LIST_NATIVE_RESOURCE)
                fail("NativeResource reassignment requires transfer of a strong NativeResource local");
            if (from == binding)
                fail("cannot transfer a NativeResource to itself");
            if (from->native_resource_release != binding->native_resource_release)
                fail("NativeResource release contracts do not match");
            emit_c_note_native(ctx, binding->native_resource_release);
            const char *src = emit_c_name("vo_owner_", from->name);
            fprintf(ctx->output, "    vo_native_resource_move_local(&%s, &%s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    src, dst, emit_c_name("vo_v_", from->name), src,
                    emit_c_name("vo_v_", binding->name), dst);
            return;
        }
        require_reassignable(binding);
        if (binding->exception_value)
            fail("exception values are immutable");
        slot = emit_c_name("vo_v_", binding->name);
    }
    /* Guard both evaluation and commit. A callback or suspension can
       populate the field or destroy its weak receiver during the RHS. */
    const char *absent = NULL;
    if (s->assign_if_absent) {
        if (binding->native_resource_contract.text ||
            (!has_nullable_storage(binding->type) && binding->type != WEAK))
            fail("conditional assignment requires a nullable variable or field");
        if (held)
            fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
        absent = binding->type == WEAK ? emit_c_format("!vo_weak_target(%s)", slot)
                                      : emit_c_format("!(%s).present", slot);
        fprintf(ctx->output, "    if (%s) {\n", absent);
    }
    if (binding->native_resource_contract.text) {
        const char *boundary = emit_c_lowering_cleanup_mark(ctx);
        const char *parent, *field_slot;
        Binding *field = emit_c_resource_field(ctx, destination, &parent, &field_slot);
        if (destination->weak_access)
            fprintf(ctx->output, "    if (%s) {\n", parent);
        const char *staged = emit_c_lowering_cleanup_mark(ctx);
        Expression *source = s->value;
        Expression *input = source && source->kind == TRANSFER ? source->left : NULL;
        Function *closer = field->native_resource_release;
        const char *provider = emit_c_resource_provider(field, parent);
        if (input && input->kind == FIELD) {
            const char *source_parent, *source_slot;
            Binding *from = emit_c_resource_field(ctx, input, &source_parent, &source_slot);
            emit_c_require_transferable_field(from);
            if (from->native_resource_release != closer)
                fail("NativeResource release contracts do not match");
            if (destination->weak_access)
                fprintf(ctx->output, "    if (%s)\n", parent);
            fprintf(ctx->output, "    vo_native_resource_field_to_field(&%s, (VoObject *)%s, &%s, %s);\n",
                    source_slot, parent, field_slot, provider);
        } else if (input && (input->kind == CALL || input->kind == METHOD)) {
            const char *result = stage_resource_result(ctx, input, closer);
            if (destination->weak_access)
                fprintf(ctx->output, "    if (%s)\n", parent);
            fprintf(ctx->output, "    vo_native_resource_commit_field((VoObject *)%s, &%s, &%s, %s);\n",
                    parent, field_slot, result, provider);
        } else {
            Binding *local = input && input->kind == VARIABLE ? find_local(input->token.text) : NULL;
            if (resource_borrowed(local)) fail("cannot transfer a weak resource parameter");
            if (!local || local->type != OBJECT || local->list_type != LIST_NATIVE_RESOURCE)
                fail("NativeResource field assignment requires transfer of a strong local");
            if (local->native_resource_release != closer)
                fail("NativeResource release contracts do not match");
            const char *owner = emit_c_name("vo_owner_", local->name);
            fprintf(ctx->output, "    vo_native_resource_local_to_field(&%s, (VoObject *)%s, &%s, %s);\n"
                    "    %s = (VoNativeResource *)%s.object;\n",
                    owner, parent, field_slot, provider, emit_c_name("vo_v_", local->name), owner);
        }
        emit_c_lowering_cleanup_to(ctx, staged);
        if (destination->weak_access) fputs("    }\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, boundary);
        current_this_live = 0;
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
            fprintf(ctx->output, "    vo_check_source_write(%s, NULL, 1);\n", held ? target : strong_receiver);
            const char *child = emit_c_format("vo_task_child_%d", ++ctx->temporary_id);
            const char *entry = emit_c_launch_task(ctx, source, class_type, child);
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n"
                                 "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
                    entry, held ? target : strong_receiver, slot, child);
            if (held)
                fputs("    }\n    vo_release_owner();\n", ctx->output);
            current_this_live = 0;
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
        if (binding->declaring_class)
            fprintf(ctx->output, "    vo_check_source_write(%s, NULL, 1);\n", held ? target : strong_receiver);
        if (emit_c_is_null(source)) {
            fprintf(ctx->output, "    vo_embedded_clear(&%s);\n", slot);
        } else if (!binding->declaring_class) {
            const char *owner;
            emit_c_stage_child(ctx, class_type, binding->list_type, &owner);
            fprintf(ctx->output, "    vo_embedded_clear(&%s);\n"
                                 "    %s = %s.object;\n    vo_disarm_owner(&%s);\n",
                    slot, slot, owner, owner);
        } else if (!binding->list_type) {
            /* Even implicit construction must initialize inherited value fields. */
            const char *entry, *object = emit_c_lowering_stage_object(ctx, class_type, &entry);
            if (class_type->constructor)
                emit_c_lowering_call_constructor(ctx, class_type, object, arguments);
            if (held && class_type->constructor) {
                fprintf(ctx->output, "    %s = vo_weak_target(%s);\n", target, held);
                fprintf(ctx->output, "    if (%s) {\n", target);
            }
            /* Construction can suspend before the staged owner is committed. */
            if (class_type->constructor)
                fprintf(ctx->output, "    vo_check_source_write(%s, NULL, 1);\n", held ? target : strong_receiver);
            fprintf(ctx->output, "    vo_disarm_owner(&%s);\n", entry);
            fprintf(ctx->output, "    vo_commit_child(%s, &%s, (VoObject *)%s);\n",
                    held ? target : strong_receiver, slot, object);
            if (held && class_type->constructor)
                fputs("    } else vo_release_owner();\n", ctx->output);
        } else if (binding->list_type < 0) {
            fprintf(ctx->output, "    vo_map_require(vo_map_create_field(%s, &%s, &vo_map_type_%d));\n",
                    held ? target : strong_receiver, slot, -binding->list_type);
        } else if (binding->list_type >= LIST_WEAK) {
            fprintf(ctx->output, "    vo_require_list(vo_list_create_stored(%s, &%s, %s));\n",
                    held ? target : strong_receiver, slot, emit_c_lowering_list_storage_arguments(binding->list_type));
        } else {
            fprintf(ctx->output, "    vo_require_list(vo_list_create_field(%s, &%s, &%s_type));\n",
                    held ? target : strong_receiver, slot,
                    emit_c_child_symbol(binding->class_type, binding->list_type));
        }
        if (held)
            fputs("    }\n", ctx->output);
        emit_c_lowering_cleanup_to(ctx, boundary);
        if (held)
            fputs("    }\n    vo_release_owner();\n", ctx->output);
        current_this_live = 0;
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
    if (held)
        fprintf(ctx->output, "    VoObject *%s = vo_weak_target(%s);\n", target, held);
    if (held || absent)
        fprintf(ctx->output, "    if (%s%s%s) {\n", held ? target : "",
                held && absent ? " && " : "", absent ? absent : "");
    if (held || strong_receiver)
        fprintf(ctx->output, "    vo_check_source_write(%s, %s, 0);\n",
                held ? target : strong_receiver, binding->type == WEAK ? value.code : "NULL");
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
    if (held || absent) {
        fputs("    }", ctx->output);
        if (binding->type == WEAK)
            fprintf(ctx->output, " else vo_weak_release(%s);", value.code);
        fputc('\n', ctx->output);
    }
    emit_c_lowering_cleanup_to(ctx, boundary);
    if (absent) fputs("    }\n", ctx->output);
    if (held)
        fputs("    }\n    vo_release_owner();\n", ctx->output);
    flow_stored(s, emit_c_lowering_nullable(value));
}

