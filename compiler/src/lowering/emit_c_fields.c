#include "../codegen/c/emit_c_fields.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_statics.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

int emit_c_lowering_is_struct_this(Expression *e) {
    return meo_context->current_struct && e->kind == VARIABLE && equal(e->token.text, "this");
}

const char *emit_c_lowering_struct_this_code(EmitCContext *ctx) {
    return emit_c_direct_struct_receiver(ctx->current_function) ? "(*meo_struct_receiver)" : "meo_struct_receiver";
}

const char *emit_c_lowering_strong_field_receiver(EmitCContext *ctx, Expression *base) {
    if (base->kind == VARIABLE)
        return emit_c_name("meo_v_", base->token.text);
    /* Resolve the static owner once before evaluating the RHS. Its root
       keeps the object alive through both the mutation check and store. */
    const char *target = emit_c_format("meo_static_receiver_%d", ++ctx->temporary_id);
    Value parent = emit_c_lowering_lower(ctx, base, OBJECT);
    fprintf(ctx->output, "    MeoObject *%s = (MeoObject *)%s;\n", target, parent.code);
    return target;
}

const char *emit_c_lowering_field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    if (field->static_member) {
        e->static_access = field;
        return emit_c_format("(*%s())", emit_c_static_field_getter(field));
    }
    const char *slot = emit_c_format("((%s *)(%s))->%s", emit_c_symbol("meo_class_", field->declaring_class->name),
                                     receiver, emit_c_name("meo_field_", e->token.text));
    if (!e->reply_field) return slot;
    return emit_c_format("(*(%s *)meo_reply_field((MeoObject *)(%s), &(%s), sizeof(%s), %d))",
                         emit_c_type(field->type), receiver, slot, slot, e->reply_field == 2);
}

const char *emit_c_lowering_strong_collection_receiver(EmitCContext *ctx, Expression *expression, Binding *binding) {
    if (expression->kind == VARIABLE)
        return emit_c_name("meo_v_", expression->token.text);
    if (expression->kind == FIELD && binding->static_member) {
        const char *target = emit_c_format("meo_static_collection_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = %s;\n",
                map_or_set_tag(binding->list_type) ? "MeoValueMap" : "MeoEmbeddedList",
                target, emit_c_lowering_field_code(expression, NULL));
        return target;
    }
    fail("expected a strong collection local or static property");
    return NULL;
}

const char *emit_c_lowering_callable_field_code(Expression *e, const char *receiver) {
    Binding *field = resolve_field(e);
    return emit_c_format("((%s *)(%s))->%s",
                  emit_c_symbol("meo_class_", field->declaring_class->name),
                  receiver, emit_c_name("meo_callback_", field->name));
}

Value emit_c_lower_field(EmitCContext *ctx, Expression *e) {
    if (e->left->kind == VARIABLE && !find_local(e->left->token.text)) {
        StructType *enumeration = find_struct(e->left->token);
        EnumMember *member = find_enum_member(enumeration, e->token.text);
        if (member) {
            require_visible(e->left->token, enumeration->exported);
            return (Value){emit_c_enum_member(enumeration, member), enumeration->type};
        }
        if (enumeration && enumeration->enum_type && equal(e->token.text, "count")) {
            unsigned count = 0;
            require_visible(e->left->token, enumeration->exported);
            for (EnumMember *entry = enumeration->enum_members; entry; entry = entry->next)
                count++;
            return (Value){emit_c_format("INT64_C(%u)", count), INTEGER};
        }
    }
    Binding *field = resolve_field(e);
    if (field->callable_signature) {
        const char *receiver = NULL;
        if (e->weak_access) {
            Value weak = emit_c_lowering_lower(ctx, e->left, WEAK);
            receiver = emit_c_format("meo_target_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    MeoObject *%s = %s;\n", receiver, emit_c_lowering_target_code(weak));
            const char *handle = emit_c_lowering_callable_field_code(e, receiver);
            return emit_c_lowering_read_storage(ctx, field->callable_signature->type,
                                emit_c_format("(%s ? %s : (%s){0})", receiver, handle,
                                       emit_c_type(field->callable_signature->type)));
        }
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){emit_c_name("meo_v_", local->name), OBJECT} :
                       emit_c_lowering_lower(ctx, e->left, OBJECT);
        receiver = parent.code;
        return emit_c_lowering_read_storage(ctx, field->callable_signature->type,
                            emit_c_lowering_callable_field_code(e, receiver));
    }
    if (field->static_member) {
        if (field->type == WEAK) {
            Value value = emit_c_lowering_temporary(ctx, (Value){emit_c_format("meo_weak_copy(%s)", emit_c_lowering_field_code(e, NULL)), WEAK});
            emit_c_lowering_track_weak(ctx, value.code);
            return value;
        }
        Value value = emit_c_lowering_read_storage(ctx, field->type, emit_c_lowering_field_code(e, NULL));
        return value;
    }
    const char *receiver;
    const char *result;
    if (!field->declaring_class) {
        if (field->type == EMBEDDED || field->type == WEAK) {
            /* Read the actual owner rather than cloning its containing value. */
            Expression *root = e->left;
            while (root->kind == FIELD && !root->weak_access)
                root = root->left;
            if (root->kind == VARIABLE && (!emit_c_lowering_is_struct_this(root) ||
                                           emit_c_direct_struct_receiver(ctx->current_function)))
                return (Value){emit_c_lowering_struct_place(ctx, e, 0), field->type};
        }
        Value parent = emit_c_lowering_is_struct_this(e->left) ? (Value){emit_c_lowering_struct_this_code(ctx), meo_context->current_struct->type} :
                       emit_c_lowering_lower(ctx, e->left, INVALID);
        if (emit_c_lowering_nullable(parent))
            fail("use a fallback before accessing a field of a nullable struct result");
        const char *code = emit_c_format("(%s).%s", parent.code, emit_c_field_name(field));
        if (field->native_field_type >= C_INT && field->native_field_type <= C_UINTMAX_T)
            code = emit_c_native_field_read(field->native_field_type, code);
        else if (field->native_field_type == CSTRING)
            code = emit_c_format("(const void *)(%s)", code);
        return emit_c_lowering_read_storage(ctx, field->type, code);
    }
    if (!e->weak_access) {
        Binding *local = e->left->kind == VARIABLE ? find_local(e->left->token.text) : NULL;
        Value parent = local && local->type == OBJECT ?
                       (Value){emit_c_name("meo_v_", local->name), OBJECT} :
                       emit_c_lowering_lower(ctx, e->left, OBJECT);
        result = emit_c_lowering_field_code(e, parent.code);
        return emit_c_lowering_read_storage(ctx, field->type, result);
    }
    Value weak = emit_c_lowering_lower(ctx, e->left, WEAK);
    receiver = emit_c_format("meo_target_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    MeoObject *%s = %s;\n", receiver, emit_c_lowering_target_code(weak));
    result = emit_c_lowering_field_code(e, receiver);
    if (field->type == WEAK || field->type == EMBEDDED)
        return (Value){emit_c_format("(%s ? %s : NULL)", receiver, result), field->type};
    if (has_nullable_storage(field->type))
        return emit_c_lowering_read_storage(ctx, field->type, emit_c_format("(%s ? %s : (%s){0})", receiver, result,
                                                emit_c_type(field->type)));
    Value present = emit_c_lowering_temporary(ctx, (Value){emit_c_format("(%s != NULL)", receiver), BOOL});
    int known_present = flow_live_receiver(e->left);
    Value value;
    if (field->type == TEXT)
        value = emit_c_lowering_text_temporary(ctx, emit_c_format("(%s ? meo_string_copy(%s) : (MeoString){0})", receiver, result),
                               present.code);
    else {
        const char *zero = struct_for_type(field->type) ? emit_c_format("(%s){0}", emit_c_type(field->type)) : "0";
        value = emit_c_lowering_read_storage(ctx, field->type, emit_c_format("(%s ? %s : %s)", receiver, result, zero));
        value.present = present.code;
    }
    value.known_present = known_present;
    return value;
}

/* First access can run a throwing initializer. Resolve the stable slot
   before the RHS and reuse it for both checks of a conditional write. */
const char *emit_c_static_place(EmitCContext *ctx, Expression *e, Binding *field) {
    const char *address = emit_c_format("meo_static_slot_%d", ++ctx->temporary_id);
    e->static_access = field;
    fprintf(ctx->output, "    %s *%s = %s();\n", emit_c_type(field->type), address,
            emit_c_static_field_getter(field));
    return emit_c_format("(*%s)", address);
}

const char *emit_c_lowering_struct_place(EmitCContext *ctx, Expression *e, int receiver) {
    if (emit_c_lowering_is_struct_this(e)) {
        if (!emit_c_direct_struct_receiver(ctx->current_function))
            fail("cannot mutate the receiver of a read-only struct method");
        return emit_c_lowering_struct_this_code(ctx);
    }
    if (receiver) {
        Binding *binding = e->kind == VARIABLE ? find_local(e->token.text) :
                           e->kind == FIELD ? resolve_field(e) : NULL;
        if (e->kind == VARIABLE && flow_present(binding))
            return emit_c_format("(%s).value", emit_c_name("meo_v_", binding->name));
        if (binding && has_nullable_storage(binding->type))
            fail("use a fallback before accessing a field or method of a nullable struct");
    }
    if (e->kind == VARIABLE)
        if (find_local(e->token.text) && find_local(e->token.text)->exception_value)
            return emit_c_format("(*%s)", emit_c_name("meo_v_", e->token.text));
    if (e->kind == VARIABLE)
        return emit_c_name("meo_v_", e->token.text);
    if (e->kind != FIELD || e->weak_access)
        fail("struct field assignment requires a mutable local or a field reached without '?.'");
    Binding *field = resolve_field(e);
    if (field->static_member)
        return emit_c_static_place(ctx, e, field);
    if (field->declaring_class)
        return emit_c_lowering_field_code(e, emit_c_lowering_strong_field_receiver(ctx, e->left));
    return emit_c_format("(%s).%s", emit_c_lowering_struct_place(ctx, e->left, 1), emit_c_field_name(field));
}

/* Evaluate the receiver and subscript before a write's RHS. Never form
   an out-of-range pointer, even transiently. */
const char *emit_c_native_element(EmitCContext *ctx, Expression *index, Binding *field, int write) {
    Expression *record = index->left->left;
    const char *base;
    if (write) {
        base = emit_c_lowering_struct_place(ctx, record, 1);
    } else {
        Value value = emit_c_lowering_lower(ctx, record, INVALID);
        if (emit_c_lowering_nullable(value))
            fail("use a fallback before accessing a field of a nullable struct result");
        base = value.code;
    }
    Value offset = emit_c_lowering_temporary(ctx, emit_c_lowering_expect(ctx, index->right, INTEGER));
    fprintf(ctx->output, "    if ((uint64_t)%s >= UINT64_C(%zu)) { "
            "fputs(\"MEO native array index out of bounds\\n\", stderr); meo_cleanup_and_exit(); }\n",
            offset.code, field->native_field_count);
    return emit_c_format("(%s).%s[%s]", base, emit_c_field_name(field), offset.code);
}
