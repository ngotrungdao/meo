#include "../codegen/c/emit_c_map.h"
#include "../codegen/c/emit_c_names.h"
#include "../codegen/c/emit_c_types.h"
#include "../codegen/c/emit_c_values.h"

const char *emit_c_map_entry_type(MapType *type) {
    return emit_c_format("meo_map_entry_%d", -type->id);
}

void emit_c_map_type(FILE *output, int *temporary_id, MapType *type) {
    int id = -type->id;
    const char *entry = emit_c_map_entry_type(type);
    if (type->key == EMBEDDED) {
        fprintf(output, "typedef struct { MeoMapEntry header; MeoObject *key; ");
        if (type->value != EMBEDDED && type->value != VOID)
            fprintf(output, "%s value; ", type->value == WEAK ? "MeoWeakEntry *" : emit_c_type(type->value));
        fprintf(output,
                "} %s;\n"
                "static uint64_t meo_map_hash_%d(const void *key, uint64_t seed) {\n"
                "    return meo_map_mix(seed, (uintptr_t)*(MeoObject * const *)key);\n}\n"
                "static int meo_map_equal_%d(const MeoMapEntry *entry, const void *key) {\n"
                "    return ((const %s *)entry)->key == *(MeoObject * const *)key;\n}\n"
                "static void meo_map_drop_%d(MeoMapEntry *entry) {\n",
                entry, id, id, entry, id);
        if (type->value == WEAK)
            fprintf(output, "    meo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
        fputs("}\n", output);
        if (type->value == VOID)
            fprintf(output, "static const MeoMapType meo_map_type_%d = {sizeof(%s), meo_map_hash_%d, meo_map_equal_%d, meo_map_drop_%d, offsetof(%s, key), NULL, NULL, 1};\n\n",
                    id, entry, id, id, id, entry);
        else
            fprintf(output, "static const MeoMapType meo_map_type_%d = {sizeof(%s), meo_map_hash_%d, meo_map_equal_%d, meo_map_drop_%d};\n\n",
                    id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK && type->value != VOID) {
        fprintf(output, "typedef struct { MeoMapEntry header; MeoWeakControl *key; MeoWeakEntry *weak_entry; %s } %s;\n"
                        "static uint64_t meo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return meo_map_mix(seed, (uintptr_t)*(MeoWeakControl * const *)key);\n}\n"
                        "static int meo_map_equal_%d(const MeoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(MeoWeakControl * const *)key;\n}\n"
                        "static void meo_map_drop_%d(MeoMapEntry *entry) {\n"
                        "    meo_weak_entry_drop(&((%s *)entry)->weak_entry);\n",
                type->value == EMBEDDED ? "" :
                emit_c_format("%s value;", type->value == WEAK ? "MeoWeakEntry *" : emit_c_type(type->value)),
                entry, id, id, entry, id, entry);
        if (type->value == WEAK)
            fprintf(output, "    meo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
        else
            emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
        fprintf(output, "}\nstatic const MeoMapType meo_map_type_%d = {sizeof(%s), meo_map_hash_%d, meo_map_equal_%d, meo_map_drop_%d};\n\n",
                id, entry, id, id, id);
        return;
    }
    if (type->key == WEAK) {
        fprintf(output, "typedef struct { MeoMapEntry header; MeoWeakControl *key; MeoWeakEntry *weak_entry; } %s;\n"
                        "static uint64_t meo_map_hash_%d(const void *key, uint64_t seed) {\n"
                        "    return meo_map_mix(seed, (uintptr_t)*(MeoWeakControl * const *)key);\n}\n"
                        "static int meo_map_equal_%d(const MeoMapEntry *entry, const void *key) {\n"
                        "    return ((const %s *)entry)->key == *(MeoWeakControl * const *)key;\n}\n"
                        "static void meo_map_drop_%d(MeoMapEntry *entry) {\n"
                        "    meo_weak_entry_drop(&((%s *)entry)->weak_entry);\n}\n"
                        "static MeoEmbedStatus meo_set_copy_%d(MeoValueMap *set, const MeoMapEntry *source) {\n"
                        "    MeoOwner *scope = meo_owners;\n"
                        "    MeoWeakControl *weak = meo_weak_copy(((const %s *)source)->key);\n"
                        "    MeoOwner owner;\n"
                        "    meo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    MeoEmbedStatus status = meo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    meo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static MeoEmbedStatus meo_set_observe_%d(MeoValueMap *set, MeoObject *object) {\n"
                        "    MeoOwner *scope = meo_owners;\n"
                        "    MeoWeakControl *weak = meo_weak_from_owner(object);\n"
                        "    MeoOwner owner;\n"
                        "    meo_track_weak(&owner, &weak);\n"
                        "    %s staged = {.key = weak};\n"
                        "    uint8_t added;\n"
                        "    MeoEmbedStatus status = meo_set_add_weak(set, &staged.header, offsetof(%s, weak_entry), &weak, &added);\n"
                        "    meo_cleanup_to(scope);\n"
                        "    return status;\n}\n"
                        "static void meo_set_rehome_%d(MeoValueMap *set, MeoMapEntry *entry) {\n"
                        "    ((%s *)entry)->weak_entry->collection = set;\n}\n"
                        "static const MeoMapType meo_map_type_%d = {sizeof(%s), meo_map_hash_%d, meo_map_equal_%d, meo_map_drop_%d,"
                        " offsetof(%s, key), meo_set_copy_%d, meo_set_rehome_%d, 1, meo_set_observe_%d};\n\n",
                entry, id, id, entry, id, entry, id, entry, entry, entry,
                id, entry, entry, id, entry, id, entry, id, id, id, entry, id, id, id);
        return;
    }
    const char *key = emit_c_format("*(const %s *)key", emit_c_type(type->key));
    fprintf(output, "typedef struct { MeoMapEntry header; %s key; ", emit_c_type(type->key));
    if (type->value != EMBEDDED && type->value != VOID)
        fprintf(output, "%s value; ", type->value == WEAK ? "MeoWeakEntry *" : emit_c_type(type->value));
    fprintf(output, "} %s;\n", entry);
    fprintf(output, "static uint64_t meo_map_hash_%d(const void *key, uint64_t seed) {\n"
                    "    return %s;\n}\n", id, emit_c_map_hash_code(type->key, key, "seed"));
    Value left = emit_c_unpack_storage((Value){emit_c_format("((const %s *)entry)->key", entry), type->key}, NULL);
    Value right = emit_c_unpack_storage((Value){key, type->key}, NULL);
    fprintf(output, "static int meo_map_equal_%d(const MeoMapEntry *entry, const void *key) {\n"
                    "    return %s;\n}\n", id, emit_c_value_equality(left, right));
    fprintf(output, "static void meo_map_drop_%d(MeoMapEntry *entry) {\n", id);
    emit_c_drop_storage(output, emit_c_format("((%s *)entry)->key", entry), type->key);
    if (type->value == WEAK)
        fprintf(output, "    meo_weak_entry_drop(&((%s *)entry)->value);\n", entry);
    emit_c_drop_storage(output, emit_c_format("((%s *)entry)->value", entry), type->value);
    fputs("}\n", output);
    if (type->value == VOID) {
        fprintf(output, "static MeoEmbedStatus meo_set_copy_%d(MeoValueMap *set, const MeoMapEntry *source) {\n", id);
        if (emit_c_managed_value(type->key))
            fputs("    MeoOwner *scope = meo_owners;\n", output);
        const char *key_value = emit_c_format("((const %s *)source)->key", entry);
        if (emit_c_managed_struct(type->key)) {
            fprintf(output, "    %s staged = {0};\n"
                            "    if (!%s(&staged.key, &%s)) return MEO_EMBED_NO_MEMORY;\n", entry,
                    emit_c_struct_helper(type->key, "meo_struct_try_copy_"), key_value);
        } else {
            fprintf(output, "    %s staged = {.key = %s};\n", entry,
                    type->key == TEXT ? emit_c_format("meo_string_copy(%s)", key_value) : key_value);
            if (type->key == NULL_TEXT)
                fprintf(output, "    staged.key.value = meo_string_copy((%s).value);\n", key_value);
        }
        emit_c_track_storage(output, temporary_id, "staged.key", type->key);
        fputs("    uint8_t added;\n"
              "    MeoEmbedStatus status = meo_set_add(set, &staged.key, &staged.header, &added);\n", output);
        if (emit_c_managed_value(type->key)) {
            fputs("    if (added) {\n", output);
            emit_c_clear_moved_storage(output, "staged.key", type->key);
            fputs("    }\n    meo_cleanup_to(scope);\n", output);
        }
        fputs("    return status;\n}\n", output);
    }
    fprintf(output, "static const MeoMapType meo_map_type_%d = {sizeof(%s), meo_map_hash_%d, meo_map_equal_%d, meo_map_drop_%d",
            id, entry, id, id, id);
    if (type->value == VOID)
        fprintf(output, ", offsetof(%s, key), meo_set_copy_%d, NULL, 1", entry, id);
    fputs("};\n\n", output);
}

