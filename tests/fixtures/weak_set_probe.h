#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "weak set runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static void weak_set_probe_add(MeoValueMap *set, MeoObject *target) {
    MeoWeakControl *weak = meo_weak_from_owner(target);
    meo_map_entry_1 staged = {.key = weak};
    uint8_t added;
    CHECK(meo_set_add_weak(set, &staged.header, offsetof(meo_map_entry_1, weak_entry), &weak, &added) == MEO_EMBED_OK);
    CHECK(added && !weak);
}

static int probe_weak_set(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    MeoOwner left_owner, right_owner, target_owner;
    MeoValueMap *left = meo_map_new_owner(&left_owner, &meo_map_type_1);

    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        MeoObject *target = meo_new_owner(&target_owner, &target_type);
        weak_set_probe_add(left, target);
        CHECK(left->count == 1 && left->capacity == 8 && target->weak_block->weak_count == 1);
        meo_release_owner();
        CHECK(left->count == 0 && left->capacity == 8 && live_count == 2);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }

    MeoValueMap *right = meo_map_new_owner(&right_owner, &meo_map_type_1);
    MeoOwner first_owner, second_owner;
    MeoObject *first = meo_new_owner(&first_owner, &target_type);
    MeoObject *second = meo_new_owner(&second_owner, &target_type);
    weak_set_probe_add(left, first);
    weak_set_probe_add(right, second);
    size_t before = live_count, before_bytes = live_bytes;
    MeoMapEntry **left_table = left->table;
    unsigned failure;
    for (failure = 2; failure < 32; ++failure) {
        fail_at = attempts + failure;
        MeoEmbedStatus status = meo_set_combine(left, right, left, MEO_SET_UNION);
        fail_at = 0;
        if (status == MEO_EMBED_OK) break;
        CHECK(status == MEO_EMBED_NO_MEMORY && left->table == left_table);
        CHECK(left->count == 1 && right->count == 1);
        CHECK(first->weak_block->weak_count == 1 && second->weak_block->weak_count == 1);
        CHECK(live_count == before && live_bytes == before_bytes);
    }
    CHECK(failure < 32 && left->count == 2 && right->count == 1);
    CHECK(first->weak_block->weak_count == 1 && second->weak_block->weak_count == 2);
    meo_release_owner();
    CHECK(left->count == 1 && right->count == 0);
    meo_release_owner();
    CHECK(left->count == 0);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    return 0;
}
