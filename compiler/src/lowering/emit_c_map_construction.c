#include "../codegen/c/emit_c_map_operations_internal.h"
#include "../codegen/c/emit_c_callable.h"
#include "../codegen/c/emit_c_literals.h"
#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

void emit_c_map_embedded_store(EmitCContext *ctx, MapType *map, Expression *creation, const char *receiver,
                                     const char *held, const char *staged, const char *weak_key, int replacing) {
    Class *class_type = construction_type(creation, map->referent, map->value_collection);
    const char *check = map->key == WEAK ?
        emit_c_format("meo_map_check_weak_embedded(%s, &%s, %d)", receiver, weak_key, replacing) :
        emit_c_format("meo_map_check_embedded(%s, &%s.key, %d)", receiver, staged, replacing);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (MeoObject *)meo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    meo_map_require(%s);\n", check);
    const char *arguments = emit_c_lowering_constructor_arguments(ctx, class_type, map->value_collection, creation->arguments);
    if (held)
        emit_c_revalidate_collection(ctx, receiver, "MeoValueMap", held);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (MeoObject *)meo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    meo_map_require(%s);\n", check);
    const char *entry;
    const char *object = emit_c_stage_child(ctx, class_type, map->value_collection, &entry);
    if (!map->value_collection && class_type->constructor) {
        const char *guard = emit_c_format("meo_map_constructing_owner_%d", ++ctx->temporary_id);
        const char *weak = emit_c_format("meo_map_constructing_weak_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_from_owner((MeoObject *)%s);\n"
                        "    MeoOwner %s;\n"
                        "    meo_map_begin_construction(&%s, &%s);\n",
                weak, receiver, guard, guard, weak);
        emit_c_lowering_call_constructor(ctx, class_constructor(class_type, creation->arguments), object, arguments);
        fputs("    meo_release_owner();\n", ctx->output);
        if (held)
            emit_c_revalidate_collection(ctx, receiver, "MeoValueMap", held);
    }
    if (map->key == WEAK) {
        fprintf(ctx->output, "    meo_map_require(meo_map_put_weak_embedded(%s, &%s.header, offsetof(%s, weak_entry), &%s, &%s, %d));\n",
                receiver, staged, emit_c_map_entry_type(map), weak_key, entry, replacing);
    } else {
        if (map->key == EMBEDDED)
            fprintf(ctx->output, "    %s.key = (MeoObject *)meo_weak_target(%s);\n", staged, weak_key);
        fprintf(ctx->output, "    meo_map_require(meo_map_put_embedded(%s, &%s.key, &%s.header, &%s, %d));\n",
                receiver, staged, staged, entry, replacing);
        emit_c_clear_moved_storage(ctx->output, emit_c_format("%s.key", staged), map->key);
    }
    if (held) {
        if (!map->value_collection && class_type->constructor)
            fputs("    } else meo_release_owner();\n", ctx->output);
        fputs("    }\n", ctx->output);
    }
}

void emit_c_map_embedded_key_store(EmitCContext *ctx, MapType *map, Expression *creation, Expression *value,
                                         const char *receiver, const char *observation,
                                         const char *staged, const char *result) {
    if (!matches_embedded_constructor(creation, map->key_referent, map->key_collection))
        fail("embedded collection key expects new %s(...)",
             emit_c_lowering_reference_type_name(map->key_referent, map->key_collection));
    Class *key_class = construction_type(creation, map->key_referent, map->key_collection);
    fprintf(ctx->output, "    if (%s) meo_%s_require(meo_map_check_embedded_key(%s));\n",
            receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_arguments = emit_c_lowering_constructor_arguments(ctx, key_class, map->key_collection, creation->arguments);
    fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                    "    if (%s) meo_%s_require(meo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_owner;
    const char *key_object = emit_c_stage_child(ctx, key_class, map->key_collection, &key_owner);
    fprintf(ctx->output, "    %s.key = (MeoObject *)%s;\n", staged, key_object);
    if (!map->key_collection && key_class->constructor) {
        const char *weak = emit_c_format("meo_key_construction_weak_%d", ++ctx->temporary_id);
        const char *guard = emit_c_format("meo_key_construction_owner_%d", ++ctx->temporary_id);
        const char *active = emit_c_format("meo_key_construction_active_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n"
                        "    MeoOwner %s = {0};\n"
                        "    int %s = meo_map_begin_construction_if_live(&%s, &%s);\n",
                weak, observation, guard, active, guard, weak);
        emit_c_lowering_call_constructor(ctx, class_constructor(key_class, creation->arguments), key_object, key_arguments);
        fprintf(ctx->output, "    if (%s) meo_release_owner();\n", active);
    }
    fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                    "    if (%s) meo_%s_require(meo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);

    if (map->value == VOID) {
        fprintf(ctx->output, "    if (%s) meo_set_require(meo_set_add_embedded(%s, &%s.key, &%s.header, &%s, &%s));\n",
                receiver, receiver, staged, staged, key_owner, result);
        return;
    }

    if (map->value == EMBEDDED) {
        Class *value_class = construction_type(value, map->referent, map->value_collection);
        const char *value_arguments = emit_c_lowering_constructor_arguments(ctx, value_class, map->value_collection, value->arguments);
        fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                        "    if (%s) meo_map_require(meo_map_check_embedded_key(%s));\n",
                receiver, observation, receiver, receiver);
        const char *value_owner;
        const char *value_object = emit_c_stage_child(ctx, value_class, map->value_collection, &value_owner);
        if (!map->value_collection && value_class->constructor) {
            const char *weak = emit_c_format("meo_value_construction_weak_%d", ++ctx->temporary_id);
            const char *guard = emit_c_format("meo_value_construction_owner_%d", ++ctx->temporary_id);
            const char *active = emit_c_format("meo_value_construction_active_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    MeoWeakControl *%s = meo_weak_copy(%s);\n"
                            "    MeoOwner %s = {0};\n"
                            "    int %s = meo_map_begin_construction_if_live(&%s, &%s);\n",
                    weak, observation, guard, active, guard, weak);
            emit_c_lowering_call_constructor(ctx, class_constructor(value_class, value->arguments), value_object, value_arguments);
            fprintf(ctx->output, "    if (%s) meo_release_owner();\n", active);
        }
        fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                        "    if (%s) meo_map_require(meo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, &%s, 1));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner, value_owner);
        return;
    }

    if (map->value == WEAK) {
        const char *weak_value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, value, map->referent, map->value_collection), WEAK}).code;
        emit_c_lowering_track_weak(ctx, weak_value);
        fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                        "    if (%s) meo_map_require(meo_map_put_embedded_key_weak(%s, &%s.key, &%s.header, &%s, offsetof(%s, value), &%s));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner,
                emit_c_map_entry_type(map), weak_value);
        return;
    }

    Value stored = emit_c_lowering_expect(ctx, value, map->value);
    const char *value_slot = emit_c_format("%s.value", staged);
    fprintf(ctx->output, "    %s.value = %s;\n", staged, emit_c_lowering_storage_code(stored, map->value, 1));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, value_slot, map->value);
    fprintf(ctx->output, "    %s = (MeoValueMap *)meo_weak_target(%s);\n"
                    "    if (%s) meo_map_require(meo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, NULL, 1));\n",
            receiver, observation, receiver, receiver, staged, staged, key_owner);
    if (emit_c_managed_value(map->value))
        fprintf(ctx->output, "    if (%s) %s = (%s){0};\n",
                receiver, value_slot, emit_c_type(map->value));
}
