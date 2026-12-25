#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "dual weak map runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static MeoEmbedStatus dual_weak_put(MeoValueMap *map, MeoWeakControl **key, MeoWeakControl **value, int insert_only) {
    meo_map_entry_1 staged = {.key = *key};
    return meo_map_put_weak_pair(map, &staged.header, insert_only,
                                offsetof(meo_map_entry_1, weak_entry), key,
                                offsetof(meo_map_entry_1, value), value);
}

static int probe_dual_weak_map(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    MeoOwner map_owner, first_owner, second_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        MeoObject *first = meo_new_owner(&first_owner, &target_type);
        MeoObject *second = i % 3 == 2 ? first : meo_new_owner(&second_owner, &target_type);
        MeoWeakControl *key = meo_weak_from_owner(i % 3 == 1 ? second : first);
        MeoWeakControl *value = meo_weak_from_owner(i % 3 == 1 ? first : second);
        CHECK(dual_weak_put(map, &key, &value, 0) == MEO_EMBED_OK && !key && !value);
        CHECK(map->count == 1 && map->capacity == 8);
        if (first == second)
            CHECK(first->weak_block->weak_count == 2);
        else
            CHECK(first->weak_block->weak_count == 1 && second->weak_block->weak_count == 1);
        meo_release_owner();
        CHECK(map->count == 0);
        if (first != second)
            meo_release_owner();
        CHECK(map->capacity == 8 && live_count == 2);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }

    MeoOwner value_owner, key_owners[5], replacement_owner;
    MeoObject *shared = meo_new_owner(&value_owner, &target_type);
    MeoObject *keys[5];
    for (size_t i = 0; i < 4; ++i) {
        keys[i] = meo_new_owner(&key_owners[i], &target_type);
        MeoWeakControl *key = meo_weak_from_owner(keys[i]);
        MeoWeakControl *value = meo_weak_from_owner(shared);
        CHECK(dual_weak_put(map, &key, &value, 0) == MEO_EMBED_OK && !key && !value);
    }
    CHECK(map->count == 4 && map->capacity == 8 && shared->weak_block->weak_count == 4);
    MeoObject *replacement = meo_new_owner(&replacement_owner, &target_type);
    MeoWeakControl *update_key = meo_weak_from_owner(keys[0]);
    MeoWeakControl *update_value = meo_weak_from_owner(replacement);
    size_t before = live_count, before_bytes = live_bytes;
    for (unsigned failure = 1; failure <= 2; ++failure) {
        fail_at = attempts + failure;
        CHECK(dual_weak_put(map, &update_key, &update_value, 0) == MEO_EMBED_NO_MEMORY);
        fail_at = 0;
        meo_map_entry_1 *old = (meo_map_entry_1 *)meo_map_at(map, &update_key);
        CHECK(old && old->value->block == shared->weak_block && map->count == 4);
        CHECK(update_key && update_value && live_count == before && live_bytes == before_bytes);
        CHECK(shared->weak_block->weak_count == 4 && replacement->weak_block->weak_count == 1);
    }
    CHECK(dual_weak_put(map, &update_key, &update_value, 0) == MEO_EMBED_OK && !update_key && !update_value);
    CHECK(shared->weak_block->weak_count == 3 && replacement->weak_block->weak_count == 1);
    meo_release_owner();
    CHECK(map->count == 3);

    keys[4] = meo_new_owner(&key_owners[4], &target_type);
    MeoWeakControl *fifth_key = meo_weak_from_owner(keys[4]);
    MeoWeakControl *fifth_value = meo_weak_from_owner(shared);
    before = live_count;
    before_bytes = live_bytes;
    MeoMapEntry **table = map->table;
    for (unsigned failure = 1; failure <= 4; ++failure) {
        fail_at = attempts + failure;
        CHECK(dual_weak_put(map, &fifth_key, &fifth_value, 0) == MEO_EMBED_NO_MEMORY);
        fail_at = 0;
        CHECK(fifth_key && fifth_value && map->table == table && map->count == 3 && map->capacity == 8);
        CHECK(live_count == before && live_bytes == before_bytes && !meo_map_at(map, &fifth_key));
    }
    CHECK(dual_weak_put(map, &fifth_key, &fifth_value, 0) == MEO_EMBED_OK && !fifth_key && !fifth_value);
    CHECK(map->count == 4);
    for (size_t i = 0; i < 5; ++i)
        meo_release_owner();
    CHECK(map->count == 0 && !shared->weak_block);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    return 0;
}
