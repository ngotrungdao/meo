#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "embedded set algebra probe failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static MeoObject *probe_owned_set_add(MeoValueMap *set) {
    static const MeoTypeInfo type = {sizeof(MeoObject)};
    MeoOwner owner;
    MeoObject *object = meo_new_owner(&owner, &type);
    meo_map_entry_2 staged = {.key = object};
    uint8_t added;
    meo_set_require(meo_set_add_embedded(set, &staged.key, &staged.header, &owner, &added));
    if (!added)
        abort();
    return object;
}

static int probe_embedded_set_algebra(void) {
    MeoOwner destination_owner, right_owner, left_owner;
    MeoValueMap *destination = meo_map_new_owner(&destination_owner, &meo_map_type_1);
    MeoValueMap *right = meo_map_new_owner(&right_owner, &meo_map_type_2);
    MeoValueMap *left = meo_map_new_owner(&left_owner, &meo_map_type_2);
    MeoObject *keys[4];
    keys[0] = probe_owned_set_add(left);
    keys[1] = probe_owned_set_add(left);
    keys[2] = probe_owned_set_add(right);
    keys[3] = probe_owned_set_add(right);
    for (size_t i = 0; i < 4; ++i)
        CHECK(meo_set_observe_1(destination, keys[3 - i]) == MEO_EMBED_OK);
    size_t before_blocks = live_count, before_bytes = live_bytes;
    MeoMapEntry **old_table = destination->table;
    unsigned failure;
    for (failure = 2; failure < 32; ++failure) {
        fail_at = attempts + failure;
        MeoEmbedStatus status = meo_set_combine_embedded(left, right, destination, MEO_SET_UNION);
        fail_at = 0;
        if (status == MEO_EMBED_OK)
            break;
        CHECK(status == MEO_EMBED_NO_MEMORY && destination->table == old_table);
        CHECK(destination->count == 4 && left->count == 2 && right->count == 2);
        CHECK(live_count == before_blocks && live_bytes == before_bytes);
        for (size_t i = 0; i < 4; ++i) {
            meo_map_entry_1 *entry = (meo_map_entry_1 *)meo_map_ordered(destination)[i];
            CHECK(meo_weak_target(entry->key) == keys[3 - i]);
            CHECK(keys[i]->weak_block->weak_count == 1);
        }
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
    }
    CHECK(failure < 32 && destination->count == 4);
    for (size_t i = 0; i < 4; ++i) {
        meo_map_entry_1 *entry = (meo_map_entry_1 *)meo_map_ordered(destination)[i];
        CHECK(meo_weak_target(entry->key) == keys[i]);
    }
    meo_release_owner();
    CHECK(destination->count == 2 && right->count == 2);
    meo_release_owner();
    CHECK(destination->count == 0);
    meo_release_owner();
    CHECK(!live_count && !meo_owners);
    return 0;
}
