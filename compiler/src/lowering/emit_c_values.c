#include "../codegen/c/emit_c_values.h"
#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"

int emit_c_managed_struct(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return structure && structure->managed;
}

int emit_c_has_callable_weak_references(StructType *structure) {
    if (structure->callable_type)
        return 1;
    for (Binding *field = structure->fields; field; field = field->next) {
        if (field->type == WEAK)
            return 1;
        StructType *nested = struct_for_type(base_value_type(field->type));
        if (nested && emit_c_has_callable_weak_references(nested))
            return 1;
    }
    return 0;
}

const char *emit_c_struct_weak_visitor(Type type) {
    StructType *structure = struct_for_type(base_value_type(type));
    return structure && emit_c_has_callable_weak_references(structure) ?
           emit_c_symbol(has_nullable_storage(type) ? "meo_nullable_struct_visit_weak_refs_" :
                    "meo_struct_visit_weak_refs_", structure->name) : "NULL";
}

int emit_c_managed_value(Type type) {
    return base_value_type(type) == TEXT || emit_c_managed_struct(type);
}

const char *emit_c_struct_helper(Type type, const char *prefix) {
    return emit_c_symbol(has_nullable_storage(type) ? emit_c_format("meo_nullable_%s", prefix) : prefix,
                    struct_for_type(base_value_type(type))->name);
}

const char *emit_c_text_slot(const char *slot, Type type) {
    return type == NULL_TEXT ? emit_c_format("(%s).value", slot) : slot;
}

void emit_c_drop_storage(FILE *output, const char *slot, Type type) {
    if (base_value_type(type) == TEXT)
        fprintf(output, "    meo_string_release(&%s);\n", emit_c_text_slot(slot, type));
    else if (emit_c_managed_struct(type))
        fprintf(output, "    %s(&%s);\n", emit_c_struct_helper(type, "meo_struct_drop_"), slot);
}

Value emit_c_unpack_storage(Value storage, const char *guard) {
    if (!has_nullable_storage(storage.type))
        return (Value){storage.code, storage.type, guard};
    const char *present = emit_c_format("(%s).present", storage.code);
    if (guard)
        present = emit_c_format("(%s && %s)", guard, present);
    return (Value){emit_c_format("(%s).value", storage.code), base_value_type(storage.type), present};
}

const char *emit_c_value_equality(Value left, Value right) {
    StructType *structure = struct_for_type(left.type);
    const char *same = structure && !structure->enum_type ?
                       emit_c_format("%s(%s, %s)", emit_c_symbol("meo_struct_equal_", structure->name),
                              left.code, right.code) : left.type == TEXT ?
                       emit_c_format("meo_string_equal(%s, %s)", left.code, right.code) :
                       emit_c_format("(%s == %s)", left.code, right.code);
    if (!left.present && !right.present)
        return same;
    const char *left_present = left.present ? left.present : "1";
    const char *right_present = right.present ? right.present : "1";
    return emit_c_format("((%s) == (%s) && (!(%s) || %s))",
                  left_present, right_present, left_present, same);
}

const char *emit_c_map_hash_code(Type type, const char *value, const char *seed) {
    if (has_nullable_storage(type)) {
        const char *present = emit_c_format("(%s).present", value);
        const char *payload = emit_c_format("(%s).value", value);
        const char *present_seed = emit_c_format("meo_map_mix(%s, 1)", seed);
        return emit_c_format("(%s ? %s : meo_map_mix(%s, 0))", present,
                      emit_c_map_hash_code(base_value_type(type), payload, present_seed), seed);
    }
    StructType *structure = struct_for_type(type);
    if (structure && !structure->enum_type)
        return emit_c_format("%s(%s, %s)", emit_c_symbol("meo_struct_hash_", structure->name), value, seed);
    return type == TEXT ? emit_c_format("meo_map_hash_text(%s, %s)", seed, value) :
           emit_c_format("meo_map_mix(%s, (uint64_t)(%s))", seed, value);
}

const char *emit_c_track_text(FILE *output, int *temporary_id, const char *slot) {
    const char *entry = emit_c_format("meo_cleanup_%d", ++(*temporary_id));
    fprintf(output, "    MeoOwner %s;\n    meo_track_text(&%s, &%s);\n", entry, entry, slot);
    return entry;
}

const char *emit_c_track_storage(FILE *output, int *temporary_id, const char *slot, Type type) {
    if (base_value_type(type) == TEXT) {
        return emit_c_track_text(output, temporary_id, emit_c_text_slot(slot, type));
    } else if (emit_c_managed_struct(type)) {
        const char *entry = emit_c_format("meo_cleanup_%d", ++(*temporary_id));
        fprintf(output, "    MeoOwner %s;\n"
                        "    meo_track_value(&%s, &%s, %s, %s);\n",
                entry, entry, slot, emit_c_struct_helper(type, "meo_struct_drop_"),
                emit_c_struct_weak_visitor(type));
        return entry;
    }
    return NULL;
}

void emit_c_clear_moved_storage(FILE *output, const char *slot, Type type) {
    if (emit_c_managed_value(type))
        fprintf(output, "    %s = (%s){0};\n", slot, emit_c_type(type));
}

int emit_c_is_null(Expression *e) {
    return is_null_literal(e);
}

const char *emit_c_lowering_list_storage_arguments(int list_type) {
    if (weak_list(list_type))
        return "sizeof(MeoWeakEntry *), meo_weak_entry_drop";
    Type type = list_element_type(list_type);
    const char *drop = type == TEXT ? "meo_list_drop_text" :
                       type == NULL_TEXT ? "meo_list_drop_maybe_text" :
                       emit_c_managed_struct(type) ? emit_c_struct_helper(type, "meo_struct_drop_") : "NULL";
    return emit_c_format("sizeof(%s), %s", emit_c_type(type), drop);
}

Value emit_c_lowering_temporary(EmitCContext *ctx, Value value) {
    const char *name = emit_c_format("meo_tmp_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %s%s %s = %s;\n",
            emit_c_internal_local(ctx), emit_c_type(value.type), name, value.code);
    return (Value){name, value.type, value.present, 0, value.known_present};
}

int emit_c_lowering_nullable(Value value) {
    return value.present && !value.known_present;
}

const char *emit_c_lowering_cleanup_mark(EmitCContext *ctx) {
    const char *name = emit_c_format("meo_mark_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %sMeoOwner *%s = meo_owners;\n", emit_c_internal_local(ctx), name);
    return name;
}

void emit_c_lowering_cleanup_to(EmitCContext *ctx, const char *name) {
    fprintf(ctx->output, "    meo_cleanup_to(%s);\n", name);
}

Value emit_c_lowering_text_temporary(EmitCContext *ctx, const char *code, const char *present) {
    Value value = emit_c_lowering_temporary(ctx, (Value){code, TEXT, present});
    emit_c_track_text(ctx->output, &ctx->temporary_id, value.code);
    value.owned = 1;
    return value;
}

const char *emit_c_lowering_take_text(Value value) {
    return value.owned ? emit_c_format("meo_string_take(&%s)", value.code) : value.code;
}

const char *emit_c_lowering_storage_code(Value value, Type type, int transfer) {
    const char *data = transfer && value.type == TEXT ? emit_c_lowering_take_text(value) : value.code;
    if (transfer && emit_c_managed_struct(type))
        data = value.owned ? emit_c_format("%s(&%s)", emit_c_struct_helper(base_value_type(type), "meo_struct_take_"), value.code) :
                             emit_c_format("%s(%s)", emit_c_struct_helper(base_value_type(type), "meo_struct_copy_"), value.code);
    if (!has_nullable_storage(type))
        return data;
    return emit_c_format("(%s){%s, %s}", emit_c_type(type), value.present ? value.present : "1", data);
}

Value emit_c_lowering_read_storage(EmitCContext *ctx, Type type, const char *code) {
    if (has_nullable_storage(type)) {
        Value data = emit_c_unpack_storage(emit_c_lowering_temporary(ctx, (Value){code, type}), NULL);
        if (data.type == TEXT)
            return emit_c_lowering_text_temporary(ctx, emit_c_format("meo_string_copy(%s)", data.code), data.present);
        if (emit_c_managed_struct(data.type)) {
            Value copy = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", emit_c_struct_helper(data.type, "meo_struct_copy_"), data.code), data.type, data.present});
            emit_c_track_storage(ctx->output, &ctx->temporary_id, copy.code, copy.type);
            copy.owned = 1;
            return copy;
        }
        return data;
    }
    if (type == TEXT)
        return emit_c_lowering_text_temporary(ctx, emit_c_format("meo_string_copy(%s)", code), NULL);
    if (emit_c_managed_struct(type)) {
        Value copy = emit_c_lowering_temporary(ctx, (Value){emit_c_format("%s(%s)", emit_c_struct_helper(type, "meo_struct_copy_"), code), type});
        emit_c_track_storage(ctx->output, &ctx->temporary_id, copy.code, type);
        copy.owned = 1;
        return copy;
    }
    return (Value){code, type};
}

Value emit_c_lowering_owned_result(EmitCContext *ctx, Value storage, const char *guard) {
    Value value = emit_c_unpack_storage(storage, guard);
    if (emit_c_managed_value(value.type)) {
        emit_c_track_storage(ctx->output, &ctx->temporary_id, storage.code, storage.type);
        value.owned = 1;
    }
    return value;
}

const char *emit_c_lowering_target_code(Value value) {
    return value.type == EMBEDDED ? value.code : emit_c_format("meo_weak_target(%s)", value.code);
}

/* The returned expression produces one owned handle. Its caller must store or release it. */
const char *emit_c_lowering_acquire_weak(EmitCContext *ctx, Expression *e, Class *expected, int list_type) {
    if (!e || emit_c_is_null(e))
        return "NULL";
    Binding *source = checked_reference_source(e, expected, list_type);
    if (source->type == OBJECT) {
        if (source->local_owner) {
            source->local_owner->owner_exposed = 1;
            if (!e->readonly_argument) source->local_owner->callback_exposed = 1;
        }
        if (equal(source->name, "this"))
            fail("constructor 'this' cannot escape");
        const char *owner = e->kind == VARIABLE ? emit_c_name("meo_v_", e->token.text) :
                            emit_c_lowering_lower(ctx, e, OBJECT).code;
        return emit_c_format("meo_weak_from_owner((MeoObject *)%s)", owner);
    }
    if (source->type == EMBEDDED)
        return emit_c_format("meo_weak_from_owner(%s)", emit_c_lowering_lower(ctx, e, EMBEDDED).code);
    return emit_c_format("meo_weak_copy(%s)", emit_c_lowering_lower(ctx, e, WEAK).code);
}

/* The caller tracks the handle through argument evaluation and unwind.
   Reload from that handle at commit, never from the earlier raw target. */
void emit_c_guard_weak(EmitCContext *ctx, const char *handle) {
    fprintf(ctx->output, "    if (meo_weak_target(%s)) {\n", handle);
}

void emit_c_revalidate_collection(EmitCContext *ctx, const char *slot, const char *type, const char *handle) {
    fprintf(ctx->output, "    %s = (%s *)meo_weak_target(%s);\n    if (%s) {\n", slot, type, handle, slot);
}

void emit_c_lowering_track_weak(EmitCContext *ctx, const char *slot) {
    const char *entry = emit_c_format("meo_cleanup_%d", ++ctx->temporary_id);
    fprintf(ctx->output, "    %sMeoOwner %s;\n    meo_track_weak(&%s, &%s);\n",
            emit_c_internal_local(ctx), entry, entry, slot);
}

Value emit_c_lowering_weak_result_temporary(EmitCContext *ctx) {
    Value value = emit_c_lowering_temporary(ctx, (Value){"NULL", WEAK});
    emit_c_lowering_track_weak(ctx, value.code);
    return value;
}

