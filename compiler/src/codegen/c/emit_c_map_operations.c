#include "emit_c_lowering.h"
#include "emit_c_callable.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

static Value lower_set_combine(EmitCContext *ctx, Expression *e, Binding *binding, const char *operation) {
    Expression *right = e->arguments;
    Expression *destination = right ? right->next : NULL;
    if (!destination || destination->next || right->argument_label || destination->argument_label)
        fail("%s expects a set and a destination set as positional arguments", e->token.text);
    MapType *source_type = map_type(binding->list_type);
    int embedded = source_type->key == EMBEDDED;
    int destination_type = binding->list_type;
    if (embedded && !emit_c_is_null(destination)) {
        Binding *target = object_binding(destination);
        MapType *target_type = target->list_type < 0 ? map_type(target->list_type) : NULL;
        if (!target_type || target_type->key != WEAK || target_type->value != VOID ||
            target_type->key_referent != source_type->key_referent)
            fail("embedded set algebra requires a weak set destination with the same element type");
        destination_type = target->list_type;
    }
    const char *outer = emit_c_lowering_cleanup_mark(ctx);
    const char *held = NULL;
    const char *left = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, NULL, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
        left = emit_c_format("(VoValueMap *)vo_weak_target(%s)", held);
    }
    const char *arguments = emit_c_lowering_cleanup_mark(ctx);
    const char *other = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, right, NULL, binding->list_type), WEAK}).code;
    emit_c_lowering_track_weak(ctx, other);
    const char *target = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, destination, NULL, destination_type), WEAK}).code;
    emit_c_lowering_track_weak(ctx, target);
    fprintf(ctx->output, "    if (%s && vo_weak_target(%s) && vo_weak_target(%s))\n"
                    "        vo_set_require(vo_set_combine%s(%s, (VoValueMap *)vo_weak_target(%s),\n"
                    "                                      (VoValueMap *)vo_weak_target(%s), %s));\n",
            left, other, target, embedded ? "_embedded" : "", left, other, target, operation);
    emit_c_lowering_cleanup_to(ctx, arguments);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, outer);
    return (Value){"(void)0", VOID};
}

static void lower_map_embedded_store(EmitCContext *ctx, MapType *map, Expression *creation, const char *receiver,
                                     const char *held, const char *staged, const char *weak_key, int replacing) {
    Class *class_type = map->referent;
    const char *check = map->key == WEAK ?
        emit_c_format("vo_map_check_weak_embedded(%s, &%s, %d)", receiver, weak_key, replacing) :
        emit_c_format("vo_map_check_embedded(%s, &%s.key, %d)", receiver, staged, replacing);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    vo_map_require(%s);\n", check);
    const char *arguments = emit_c_lowering_constructor_arguments(ctx, class_type, 0, creation->arguments);
    if (held)
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
    if (map->key == EMBEDDED)
        fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
    fprintf(ctx->output, "    vo_map_require(%s);\n", check);
    const char *entry;
    const char *object = emit_c_lowering_stage_object(ctx, class_type, &entry);
    if (class_type->constructor) {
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
        if (class_type->constructor)
            fputs("    } else vo_release_owner();\n", ctx->output);
        fputs("    }\n", ctx->output);
    }
}

static void lower_map_embedded_key_store(EmitCContext *ctx, MapType *map, Expression *creation, Expression *value,
                                         const char *receiver, const char *observation,
                                         const char *staged, const char *result) {
    if (!creation || creation->kind != NEW_OBJECT || creation->list_type ||
        require_class(creation->token) != map->key_referent)
        fail("embedded collection key expects new %s(...)", map->key_referent->name.text);
    require_concrete(map->key_referent);
    fprintf(ctx->output, "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_arguments = emit_c_lowering_constructor_arguments(ctx, map->key_referent, 0, creation->arguments);
    fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                    "    if (%s) vo_%s_require(vo_map_check_embedded_key(%s));\n",
            receiver, observation, receiver, map->value == VOID ? "set" : "map", receiver);
    const char *key_owner;
    const char *key_object = emit_c_lowering_stage_object(ctx, map->key_referent, &key_owner);
    fprintf(ctx->output, "    %s.key = (VoObject *)%s;\n", staged, key_object);
    if (map->key_referent->constructor) {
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
        if (!value || value->kind != NEW_OBJECT || value->list_type ||
            require_class(value->token) != map->referent)
            fail("embedded map value expects new %s(...)", map->referent->name.text);
        require_concrete(map->referent);
        const char *value_arguments = emit_c_lowering_constructor_arguments(ctx, map->referent, 0, value->arguments);
        fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n"
                        "    if (%s) vo_map_require(vo_map_check_embedded_key(%s));\n",
                receiver, observation, receiver, receiver);
        const char *value_owner;
        const char *value_object = emit_c_lowering_stage_object(ctx, map->referent, &value_owner);
        if (map->referent->constructor) {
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
        const char *weak_value = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, value, map->referent, LIST_NONE), WEAK}).code;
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

Value emit_c_lowering_map_operation(EmitCContext *ctx, Expression *e, Binding *binding, Expression *replacement) {
    MapType *map = map_type(binding->list_type);
    int indexed = e->kind == INDEX;
    int set = map->value == VOID;
    const char *kind = set ? "set" : "map";
    if (set) {
        if (equal(e->token.text, "union"))
            return lower_set_combine(ctx, e, binding, "VO_SET_UNION");
        if (equal(e->token.text, "intersection"))
            return lower_set_combine(ctx, e, binding, "VO_SET_INTERSECTION");
        if (equal(e->token.text, "difference"))
            return lower_set_combine(ctx, e, binding, "VO_SET_DIFFERENCE");
    }
    int adding = set && equal(e->token.text, "add");
    int reading = indexed && !replacement;
    int inserting = !set && !indexed && equal(e->token.text, "insert");
    int embedded = map->value == EMBEDDED;
    int embedded_key_store = map->key == EMBEDDED && (adding || inserting);
    int replacing = !indexed && embedded && equal(e->token.text, "replace");
    int storing = inserting || replacing || replacement;
    int removing = !indexed && equal(e->token.text, "remove");
    int checking = !indexed && equal(e->token.text, set ? "contains" : "containsKey");
    int counting = !indexed && equal(e->token.text, "count");
    int empty = !indexed && equal(e->token.text, "isEmpty");
    int clearing = !indexed && equal(e->token.text, "clear");
    int pruning = !indexed && map->value == WEAK && equal(e->token.text, "removeExpired");
    Expression *key = indexed ? e->right : e->arguments;
    if (!indexed && !storing && !removing && !checking && !counting && !empty && !clearing && !pruning && !adding)
        fail("unknown %s method '%s'", kind, e->token.text);
    if (replacement && embedded)
        fail("embedded map elements require insert or replace with a constructor");
    if (!indexed) {
        unsigned count = 0;
        for (Expression *arg = key; arg; arg = arg->next) {
            if (arg->argument_label)
                fail("%s methods use positional arguments", kind);
            ++count;
        }
        unsigned expected = storing ? 2 : removing || checking || adding ? 1 : 0;
        if (count != expected)
            fail("%s method '%s' expects %u argument(s)", kind, e->token.text, expected);
    }
    if (embedded && storing) {
        Expression *creation = key->next;
        if (creation->kind != NEW_OBJECT || creation->list_type ||
            require_class(creation->token) != map->referent)
            fail("embedded map %s expects a key and new %s(...)", e->token.text, map->referent->name.text);
        require_concrete(map->referent);
    }
    Type type = reading ? map->value : checking || removing || empty || adding ? BOOL :
                counting || pruning ? INTEGER : VOID;
    const char *result = NULL, *present = NULL;
    if (type != VOID) {
        result = emit_c_format("vo_map_result_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s %s = {0};\n", emit_c_type(type), result);
        if (type == WEAK)
            emit_c_lowering_track_weak(ctx, result);
        else
            emit_c_track_storage(ctx->output, &ctx->temporary_id, result, type);
        if (type != WEAK && type != EMBEDDED && (reading || e->weak_access)) {
            present = emit_c_format("vo_map_present_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    uint8_t %s = 0;\n", present);
        }
    }
    const char *scope = emit_c_lowering_cleanup_mark(ctx);
    const char *held = NULL;
    const char *receiver = e->weak_access ? NULL : emit_c_lowering_strong_collection_receiver(ctx, e->left, binding);
    if (e->weak_access) {
        held = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, e->left, NULL, binding->list_type), WEAK}).code;
        emit_c_lowering_track_weak(ctx, held);
        fprintf(ctx->output, "    if (vo_weak_target(%s)) {\n", held);
        receiver = emit_c_format("vo_map_target_%d", ++ctx->temporary_id);
    }
    const char *key_scope = emit_c_lowering_cleanup_mark(ctx);
    const char *entry_type = emit_c_map_entry_type(map);
    const char *staged = NULL;
    const char *weak_key = NULL;
    const char *observation = NULL;
    if (embedded_key_store) {
        observation = emit_c_lowering_temporary(ctx, (Value){
            held ? emit_c_format("vo_weak_copy(%s)", held) :
                   emit_c_format("vo_weak_from_owner((VoObject *)%s)", receiver), WEAK}).code;
        emit_c_lowering_track_weak(ctx, observation);
    }
    if (key) {
        staged = emit_c_format("vo_map_staged_%d", ++ctx->temporary_id);
        if (map->key == WEAK) {
            weak_key = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, key, map->key_referent, LIST_NONE), WEAK}).code;
            emit_c_lowering_track_weak(ctx, weak_key);
            fprintf(ctx->output, "    %s %s = {.key = %s};\n", entry_type, staged, weak_key);
        } else if (map->key == EMBEDDED && !embedded_key_store) {
            weak_key = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, key, map->key_referent, LIST_NONE), WEAK}).code;
            emit_c_lowering_track_weak(ctx, weak_key);
            fprintf(ctx->output, "    %s %s = {.key = (VoObject *)vo_weak_target(%s)};\n",
                    entry_type, staged, weak_key);
        } else if (map->key == EMBEDDED) {
            fprintf(ctx->output, "    %s %s = {0};\n", entry_type, staged);
        } else {
            Value key_value = emit_c_lowering_expect(ctx, key, map->key);
            fprintf(ctx->output, "    %s %s = {.key = %s};\n", entry_type, staged,
                    emit_c_lowering_storage_code(key_value, map->key, 1));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, emit_c_format("%s.key", staged), map->key);
        }
    }
    if (held) {
        fprintf(ctx->output, "    VoValueMap *%s = (VoValueMap *)vo_weak_target(%s);\n", receiver, held);
        fprintf(ctx->output, "    if (%s) {\n", receiver);
    }
    const char *match_scope = emit_c_lowering_cleanup_mark(ctx);
    if (embedded_key_store) {
        lower_map_embedded_key_store(ctx, map, key, inserting ? key->next : NULL,
                                     receiver, observation, staged, result);
    } else if (adding) {
        if (weak_key)
            fprintf(ctx->output, "    vo_set_require(vo_set_add_weak(%s, &%s.header, offsetof(%s, weak_entry), &%s, &%s));\n",
                    receiver, staged, entry_type, weak_key, result);
        else
            fprintf(ctx->output, "    vo_set_require(vo_set_add(%s, &%s.key, &%s.header, &%s));\n",
                    receiver, staged, staged, result);
        if (emit_c_managed_value(map->key)) {
            fprintf(ctx->output, "    if (%s) {\n", result);
            emit_c_clear_moved_storage(ctx->output, emit_c_format("%s.key", staged), map->key);
            fputs("    }\n", ctx->output);
        }
    } else if (storing && embedded) {
        lower_map_embedded_store(ctx, map, key->next, receiver, held, staged, weak_key, replacing);
    } else if (storing) {
        Expression *input = inserting ? key->next : replacement;
        const char *weak = NULL;
        const char *value_slot = emit_c_format("%s.value", staged);
        if (map->value == WEAK) {
            weak = emit_c_lowering_temporary(ctx, (Value){emit_c_lowering_acquire_weak(ctx, input, map->referent, LIST_NONE), WEAK}).code;
            emit_c_lowering_track_weak(ctx, weak);
        } else {
            Value value = emit_c_lowering_expect(ctx, input, map->value);
            fprintf(ctx->output, "    %s.value = %s;\n", staged, emit_c_lowering_storage_code(value, map->value, 1));
            emit_c_track_storage(ctx->output, &ctx->temporary_id, value_slot, map->value);
        }
        if (held)
            fprintf(ctx->output, "    %s = (VoValueMap *)vo_weak_target(%s);\n    if (%s) {\n", receiver, held, receiver);
        const char *weak_live = NULL;
        if (map->key == WEAK && weak_key && weak) {
            fprintf(ctx->output, "    vo_map_require(vo_map_put_weak_pair(%s, &%s.header, %d, offsetof(%s, weak_entry), &%s, offsetof(%s, value), &%s));\n",
                    receiver, staged, inserting, entry_type, weak_key, entry_type, weak);
        } else if (map->key == WEAK && weak_key) {
            fprintf(ctx->output, "    vo_map_require(vo_map_put_weak_key(%s, &%s.header, %d, offsetof(%s, weak_entry), &%s));\n",
                    receiver, staged, inserting, entry_type, weak_key);
        } else if (map->key == EMBEDDED) {
            fprintf(ctx->output, "    %s.key = (VoObject *)vo_weak_target(%s);\n", staged, weak_key);
            fprintf(ctx->output, "    vo_map_require(vo_map_update_embedded_key(%s, &%s.key, &%s.header, %s, %s));\n",
                    receiver, staged, staged,
                    weak ? emit_c_format("offsetof(%s, value)", entry_type) : "0",
                    weak ? emit_c_format("&%s", weak) : "NULL");
        } else if (weak) {
            weak_live = emit_c_format("vo_map_value_live_%d", ++ctx->temporary_id);
            fprintf(ctx->output, "    int %s = vo_weak_target(%s) != NULL;\n", weak_live, weak);
            fprintf(ctx->output, "    vo_map_require(vo_map_put_weak(%s, &%s.key, &%s.header, %d, offsetof(%s, value), &%s));\n",
                    receiver, staged, staged, inserting, entry_type, weak);
        } else {
            fprintf(ctx->output, "    vo_map_require(vo_map_put(%s, &%s.key, &%s.header, %d));\n",
                    receiver, staged, staged, inserting);
        }
        if (weak_live && emit_c_managed_value(map->key))
            fprintf(ctx->output, "    if (%s) {\n", weak_live);
        emit_c_clear_moved_storage(ctx->output, emit_c_format("%s.key", staged), map->key);
        if (weak_live && emit_c_managed_value(map->key))
            fputs("    }\n", ctx->output);
        emit_c_clear_moved_storage(ctx->output, value_slot, map->value);
        if (held)
            fputs("    }\n", ctx->output);
    } else if (reading) {
        const char *found = emit_c_format("vo_map_found_%d", ++ctx->temporary_id);
        fprintf(ctx->output, "    %s *%s = %s(%s *)vo_map_at(%s, &%s.key)%s;\n    if (%s) {\n",
                entry_type, found, weak_key ? emit_c_format("vo_weak_target(%s) ? ", weak_key) : "",
                entry_type, receiver, staged, weak_key ? " : NULL" : "", found);
        if (type == WEAK) {
            fprintf(ctx->output, "    if (%s->value) %s = vo_weak_copy(%s->value->block);\n", found, result, found);
        } else if (type == EMBEDDED) {
            fprintf(ctx->output, "    %s = %s->header.owned;\n", result, found);
        } else {
            const char *read_scope = emit_c_lowering_cleanup_mark(ctx);
            Value copy = emit_c_lowering_read_storage(ctx, type, emit_c_format("%s->value", found));
            fprintf(ctx->output, "    %s = %s;\n    %s = 1;\n", result, emit_c_lowering_storage_code(copy, type, 1), present);
            emit_c_lowering_cleanup_to(ctx, read_scope);
        }
        fputs("    }\n", ctx->output);
    } else if (removing) {
        fprintf(ctx->output, "    %s = %svo_map_remove(%s, &%s.key);\n", result,
                weak_key ? emit_c_format("vo_weak_target(%s) && ", weak_key) : "", receiver, staged);
    } else if (checking) {
        fprintf(ctx->output, "    %s = %svo_map_at(%s, &%s.key) != NULL;\n", result,
                weak_key ? emit_c_format("vo_weak_target(%s) && ", weak_key) : "", receiver, staged);
    } else if (counting || empty) {
        fprintf(ctx->output, "    %s = %s%s->count;\n", result, counting ? "(int64_t)" : "!", receiver);
    } else if (pruning) {
        fprintf(ctx->output, "    %s = vo_map_remove_expired(%s, offsetof(%s, value));\n",
                result, receiver, entry_type);
    } else {
        fprintf(ctx->output, "    vo_map_clear(%s);\n", receiver);
    }
    if (present && !reading)
        fprintf(ctx->output, "    %s = 1;\n", present);
    emit_c_lowering_cleanup_to(ctx, match_scope);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, key_scope);
    if (held)
        fputs("    }\n", ctx->output);
    emit_c_lowering_cleanup_to(ctx, scope);
    if (embedded && (storing || removing || clearing))
        ctx->this_live = 0;
    Value value = emit_c_unpack_storage((Value){result ? result : "(void)0", type}, present);
    value.owned = emit_c_managed_value(value.type);
    return value;
}

