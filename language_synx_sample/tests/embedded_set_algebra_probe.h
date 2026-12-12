#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "embedded set algebra probe failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static VoObject *probe_owned_set_add(VoValueMap *set) {
    static const VoTypeInfo type = {sizeof(VoObject)};
    VoOwner owner;
    VoObject *object = vo_new_owner(&owner, &type);
    vo_map_entry_2 staged = {.key = object};
    uint8_t added;
    vo_set_require(vo_set_add_embedded(set, &staged.key, &staged.header, &owner, &added));
    if (!added)
        abort();
    return object;
}

static int probe_embedded_set_algebra(void) {
    VoOwner destination_owner, right_owner, left_owner;
    VoValueMap *destination = vo_map_new_owner(&destination_owner, &vo_map_type_1);
    VoValueMap *right = vo_map_new_owner(&right_owner, &vo_map_type_2);
    VoValueMap *left = vo_map_new_owner(&left_owner, &vo_map_type_2);
    VoObject *keys[4];
    keys[0] = probe_owned_set_add(left);
    keys[1] = probe_owned_set_add(left);
    keys[2] = probe_owned_set_add(right);
    keys[3] = probe_owned_set_add(right);
    for (size_t i = 0; i < 4; ++i)
        CHECK(vo_set_observe_1(destination, keys[3 - i]) == VO_EMBED_OK);
    size_t before_blocks = live_count, before_bytes = live_bytes;
    VoMapEntry **old_table = destination->table;
    unsigned failure;
    for (failure = 2; failure < 32; ++failure) {
        fail_at = attempts + failure;
        VoEmbedStatus status = vo_set_combine_embedded(left, right, destination, VO_SET_UNION);
        fail_at = 0;
        if (status == VO_EMBED_OK)
            break;
        CHECK(status == VO_EMBED_NO_MEMORY && destination->table == old_table);
        CHECK(destination->count == 4 && left->count == 2 && right->count == 2);
        CHECK(live_count == before_blocks && live_bytes == before_bytes);
        for (size_t i = 0; i < 4; ++i) {
            vo_map_entry_1 *entry = (vo_map_entry_1 *)vo_map_ordered(destination)[i];
            CHECK(vo_weak_target(entry->key) == keys[3 - i]);
            CHECK(keys[i]->weak_block->weak_count == 1);
        }
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
    }
    CHECK(failure < 32 && destination->count == 4);
    for (size_t i = 0; i < 4; ++i) {
        vo_map_entry_1 *entry = (vo_map_entry_1 *)vo_map_ordered(destination)[i];
        CHECK(vo_weak_target(entry->key) == keys[i]);
    }
    vo_release_owner();
    CHECK(destination->count == 2 && right->count == 2);
    vo_release_owner();
    CHECK(destination->count == 0);
    vo_release_owner();
    CHECK(!live_count && !vo_owners);
    return 0;
}
