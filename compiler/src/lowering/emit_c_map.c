#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

const char *emit_c_map_entry_type(MapType *type) {
    return emit_c_format("vo_map_entry_%d", -type->id);
}

void emit_c_map_type(FILE *output, int *temporary_id, MapType *type) {
    int id = -type->id;
    const char *entry = emit_c_map_entry_type(type);
    if (type->key == EMBEDDED) {
        fprintf(output, "typedef struct { VoMapEntry header; VoObject *key; ");
        if (type->value != EMBEDDED && type->value != VOID)
            fprintf(output, "%s value; ", type->value == WEAK ? "VoWeakEntry *" : emit_c_type(type->value));
        fprintf(output,
                "} %s;\n"
                "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                "    return vo_map_mix(seed, (uintptr_t)*(VoObject * const *)key);\n}\n"
                "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                "    return ((const %s *)entry)->key == *(VoObject * const *)key;\n}\n"
                "static void vo_map_drop_%d(VoMapEntry *entry) {\n",
                entry, id, id, entry, id);
        if (type->value == WEAK)
            fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
        fputs("}\n", output);
        if (type->value == VOID)
            fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d, offsetof(%s, key), NULL, NULL, 1};\n\n",
                    id, entry, id, id, id, entry);
        else
            fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d};\n\n",
                    id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK && type->value != VOID) {
        fprintf(output, "typedef struct { VoMapEntry header; VoWeakControl *key; VoWeakEntry *weak_entry; %s } %s;\n"
                        "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return vo_map_mix(seed, (uintptr_t)*(VoWeakControl * const *)key);\n}\n"
                        "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(VoWeakControl * const *)key;\n}\n"
                        "static void vo_map_drop_%d(VoMapEntry *entry) {\n"
                        "    vo_weak_entry_drop(&((%s *)entry)->weak_entry);\n",
                type->value == EMBEDDED ? "" :
                emit_c_format("%s value;", type->value == WEAK ? "VoWeakEntry *" : emit_c_type(type->value)),
                entry, id, id, entry, id, entry);
        if (type->value == WEAK)
            fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
        fprintf(output, "}\nstatic const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d};\n\n",
                id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK) {
        fprintf(output, "typedef struct { VoMapEntry header; VoWeakControl *key; VoWeakEntry *weak_entry; } %s;\n"
                        "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return vo_map_mix(seed, (uintptr_t)*(VoWeakControl * const *)key);\n}\n"
                        "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(VoWeakControl * const *)key;\n}\n"
                        "static void vo_map_drop_%d(VoMapEntry *entry) {\n"
                        "    vo_weak_entry_drop(&((%s *)entry)->weak_entry);\n}\n"
                        "static VoEmbedStatus vo_set_copy_%d(VoValueMap *set, const VoMapEntry *source) {\n"
                        "    VoOwner *scope = vo_owners;\n"
                        "    VoWeakControl *weak = vo_weak_copy(((const %s *)source)->key);\n"
                        "    VoOwner owner;\n"
                        "    vo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    VoEmbedStatus status = vo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    vo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static VoEmbedStatus vo_set_observe_%d(VoValueMap *set, VoObject *object) {\n"
                        "    VoOwner *scope = vo_owners;\n"
                        "    VoWeakControl *weak = vo_weak_from_owner(object);\n"
                        "    VoOwner owner;\n"
                        "    vo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    VoEmbedStatus status = vo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    vo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static void vo_set_rehome_%d(VoValueMap *set, VoMapEntry *entry) {\n"
                        "    ((%s *)entry)->weak_entry->collection = set;\n}\n"
                        "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d,"
                        " offsetof(%s, key), vo_set_copy_%d, vo_set_rehome_%d, 1, vo_set_observe_%d};\n\n",
                entry, id, id, entry, id, entry, id, entry, entry, entry,
                id, entry, entry, id, entry, id, entry, id, id, id, entry, id, id, id);
        return;
    }
    const char *key = emit_c_format("*(const %s *)key", emit_c_type(type->key));
    fprintf(output, "typedef struct { VoMapEntry header; %s key; ", emit_c_type(type->key));
    if (type->value != EMBEDDED && type->value != VOID)
        fprintf(output, "%s value; ", type->value == WEAK ? "VoWeakEntry *" : emit_c_type(type->value));
    fprintf(output, "} %s;\n", entry);
    fprintf(output, "static uint64_t vo_map_hash_%d(const void *key, uint64_t seed) {\n"
                    "    return %s;\n}\n", id, emit_c_map_hash_code(type->key, key, "seed"));
    Value left = emit_c_unpack_storage((Value){emit_c_format("((const %s *)entry)->key", entry), type->key}, NULL);
    Value right = emit_c_unpack_storage((Value){key, type->key}, NULL);
    fprintf(output, "static int vo_map_equal_%d(const VoMapEntry *entry, const void *key) {\n"
                    "    return %s;\n}\n", id, emit_c_value_equality(left, right));
    fprintf(output, "static void vo_map_drop_%d(VoMapEntry *entry) {\n", id);
    emit_c_drop_storage(output, emit_c_format("((%s *)entry)->key", entry), type->key);
    if (type->value == WEAK)
        fprintf(output, "    vo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
    emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
    fputs("}\n", output);
    if (type->value == VOID) {
        fprintf(output, "static VoEmbedStatus vo_set_copy_%d(VoValueMap *set, const VoMapEntry *source) {\n", id);
        if (emit_c_managed_value(type->key))
            fputs("    VoOwner *scope = vo_owners;\n", output);
        const char *key_value = emit_c_format("((const %s *)source)->key", entry);
        if (emit_c_managed_struct(type->key)) {
            fprintf(output, "    %s staged = {0};\n"
                            "    if (!%s(&staged.key, &%s)) return VO_EMBED_NO_MEMORY;\n", entry,
                    emit_c_struct_helper(type->key, "vo_struct_try_copy_"), key_value);
        } else {
            fprintf(output, "    %s staged = {.key = %s};\n", entry,
                    type->key == TEXT ? emit_c_format("vo_string_copy(%s)", key_value) : key_value);
            if (type->key == NULL_TEXT)
                fprintf(output, "    staged.key.value = vo_string_copy((%s).value);\n", key_value);
        }
        emit_c_track_storage(output, temporary_id, "staged.key", type->key);
        fputs("    uint8_t added;\n"
              "    VoEmbedStatus status = vo_set_add(set, &staged.key, &staged.header, &added);\n", output);
        if (emit_c_managed_value(type->key)) {
            fputs("    if (added) {\n", output);
            emit_c_clear_moved_storage(output, "staged.key", type->key);
            fputs("    }\n    vo_cleanup_to(scope);\n", output);
        }
        fputs("    return status;\n}\n", output);
    }
    fprintf(output, "static const VoMapType vo_map_type_%d = {sizeof(%s), vo_map_hash_%d, vo_map_equal_%d, vo_map_drop_%d",
            id, entry, id, id, id);
    if (type->value == VOID)
        fprintf(output, ", offsetof(%s, key), vo_set_copy_%d, NULL, 1", entry, id);
    fputs("};\n\n", output);
}

