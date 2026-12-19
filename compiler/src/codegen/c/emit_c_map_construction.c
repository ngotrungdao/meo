#include "emit_c_map_operations_internal.h"
#include "emit_c_callable.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

void emit_c_map_embedded_store(EmitCContext *ctx, MapType *map, Expression *creation, const char *receiver,
                                     const char *held, const char *staged, const char *weak_key, int replacing) {
    Class *class_type = map->referent;
    const char *check = map->key == WEAK ?
        emit_c_format("vo_map_check_weak_embedded(%s, &%s, %d)", receiver, weak_key, replacing) :
        emit_c_format("vo_map_check_embedded(%s, &%s.key, %d)", receiver, staged, replacing);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    vo_map_require(%s);\n", check);
    const char *arguments = emit_c_lowering_constructor_arguments(ctx, class_type, map->value_collection, creation->arguments);
    if (held)
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    vo_map_require(%s);\n", check);
    const char *entry;
    const char *object = emit_c_stage_child(ctx, class_type, map->value_collection, &entry);
    if (!map->value_collection && class_type->constructor) {
        const char *guard = emit_c_format("vo_map_constructing_owner_%d", ++ctx->temporary_id);
        const char *weak = emit_c_format("vo_map_constructing_weak_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_from_owner((VoObject *)%s);\n"
                        "    VoOwner %s;\n"
                        "    vo_map_begin_construction(&%s, &%s);\n",
                weak, receiver, guard, guard, weak);
        emit_c_lowering_call_constructor(ctx, class_type, object, arguments);
        fputs("    vo_release_owner();\n", ctx->output);
        if (held)
            fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
    }
    if (map->key == WEAK) {
        fprintf(ctx->output, "    vo_map_require(vo_map_put_weak_embedded(%s, &%s.header, offsetof(%s, weak_entry), &%s, &%s, %d));\n",
                receiver, staged, emit_c_map_entry_type(map), weak_key, entry, replacing);
    } else {
        if (map->key == EMBEDDED)
            fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
        fprintf(ctx->output, "    vo_map_require(vo_map_put_embedded(%s, &%s.key, &%s.header, &%s, %d));\n",
                receiver, staged, staged, entry, replacing);
        emit_c_clear_moved_storage(ctx->output, emit_c_format("%s.key", staged), map->key);
    }
    if (held) {
        if (!map->value_collection && class_type->constructor)
            fputs("    } else vo_release_owner();\n", ctx->output);
        fputs("    }\n", ctx->output);
    }
}

void emit_c_map_embedded_key_store(EmitCContext *ctx, MapType *map, Expression *creation, Expression *value,
                                         const char *receiver, const char *observation,
                                         const char *staged, const char *result) {
    if (!creation || creation->kind != NEW_OBJECT || creation->list_type != map->key_collection ||
        reference_class(creation->token, creation->list_type) != map->key_referent)
        fail("embedded collection key expects new %s(...)",
             emit_c_lowering_reference_type_name(map->key_referent, map->key_collection));
    if (!map->key_collection)
        require_concrete(map->key_referent);
    fprintf(ctx->output, "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_arguments = emit_c_lowering_constructor_arguments(ctx, map->key_referent, map->key_collection, creation->arguments);
    fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_owner;
    const char *key_object = emit_c_stage_child(ctx, map->key_referent, map->key_collection, &key_owner);
    fprintf(ctx->output, "    %s.key = (VoObject *)%s;\n", staged, key_object);
    if (!map->key_collection && map->key_referent->constructor) {
        const char *weak = emit_c_format("vo_key_construction_weak_%d", ++ctx->temporary_id);
        const char *guard = emit_c_format("vo_key_construction_owner_%d", ++ctx->temporary_id);
        const char *active = emit_c_format("vo_key_construction_active_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n"
                        "    VoOwner %s = {0};\n"
                        "    int %s = vo_map_begin_construction_if_live(&%s, &%s);\n",
                weak, observation, guard, active, guard, weak);
        emit_c_lowering_call_constructor(ctx, map->key_referent, key_object, key_arguments);
        fprintf(ctx->output, "    if (%s) vo_release_owner();\n", active);
    }
    fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);

    if (map->value == VOID) {
        fprintf(ctx->output, "    if (%s) vo_set_require(vo_set_add_embedded(%s, &%s.key, &%s.header, &%s, &%s));\n",
                receiver, receiver, staged, staged, key_owner, result);
        return;
    }

    if (map->value == EMBEDDED) {
        const char *value_arguments = emit_c_lowering_constructor_arguments(ctx, map->referent, map->value_collection, value->arguments);
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_check_embedded_key(%s));\n",
                receiver, observation, receiver, receiver);
        const char *value_owner;
        const char *value_object = emit_c_stage_child(ctx, map->referent, map->value_collection, &value_owner);
        if (!map->value_collection && map->referent->constructor) {
            const char *weak = emit_c_format("vo_value_construction_weak_%d", ++ctx->temporary_id);
            const char *guard = emit_c_format("vo_value_construction_owner_%d", ++ctx->temporary_id);
            const char *active = emit_c_format("vo_value_construction_active_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    VoWeakControl *%s = vo_weak_copy(%s);\n"
                            "    VoOwner %s = {0};\n"
                            "    int %s = vo_map_begin_construction_if_live(&%s, &%s);\n",
                    weak, observation, guard, active, guard, weak);
            emit_c_lowering_call_constructor(ctx, map->referent, value_object, value_arguments);
            fprintf(ctx->output, "    if (%s) vo_release_owner();\n", active);
        }
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, &%s, 1));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner, value_owner);
        return;
    }

    if (map->value == WEAK) {
        const char *weak_value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, value, map->referent, map->value_collection), WEAK}).code;
        emit_c_lowering_track_weak(ctx, weak_value);
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_put_embedded_key_weak(%s, &%s.key, &%s.header, &%s, offsetof(%s, value), &%s));\n",
                receiver, observation, receiver, receiver, staged, staged, key_owner,
                emit_c_map_entry_type(map), weak_value);
        return;
    }

    Value stored = emit_c_lowering_expect(ctx, value, map->value);
    const char *value_slot = emit_c_format("%s.value", staged);
    fprintf(ctx->output, "    %s.value = %s;\n", staged, emit_c_lowering_storage_code(stored, map->value, 1));
    emit_c_track_storage(ctx->output, &ctx->temporary_id, value_slot, map->value);
    fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_map_require(vo_map_put_embedded_key(%s, &%s.key, &%s.header, &%s, NULL, 1));\n",
            receiver, observation, receiver, receiver, staged, staged, key_owner);
    if (emit_c_managed_value(map->value))
        fprintf(ctx->output, "    if (%s) %s = (%s){0};\n",
                receiver, value_slot, emit_c_type(map->value));
}
