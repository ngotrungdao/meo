#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "weak set runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static void weak_set_probe_add(VoValueMap *set, VoObject *target) {
    VoWeakControl *weak = vo_weak_from_owner(target);
    vo_map_entry_1 staged = {.key = weak};
    uint8_t added;
    CHECK(vo_set_add_weak(set, &staged.header, offsetof(vo_map_entry_1, weak_entry), &weak, &added) == VO_EMBED_OK);
    CHECK(added && !weak);
}

static int probe_weak_set(void) {
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    VoOwner left_owner, right_owner, target_owner;
    VoValueMap *left = vo_map_new_owner(&left_owner, &vo_map_type_1);

    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        VoObject *target = vo_new_owner(&target_owner, &target_type);
        weak_set_probe_add(left, target);
        CHECK(left->count == 1 && left->capacity == 8 && target->weak_block->weak_count == 1);
        vo_release_owner();
        CHECK(left->count == 0 && left->capacity == 8 && live_count == 2);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }

    VoValueMap *right = vo_map_new_owner(&right_owner, &vo_map_type_1);
    VoOwner first_owner, second_owner;
    VoObject *first = vo_new_owner(&first_owner, &target_type);
    VoObject *second = vo_new_owner(&second_owner, &target_type);
    weak_set_probe_add(left, first);
    weak_set_probe_add(right, second);
    size_t before = live_count, before_bytes = live_bytes;
    VoMapEntry **left_table = left->table;
    unsigned failure;
    for (failure = 2; failure < 32; ++failure) {
        fail_at = attempts + failure;
        VoEmbedStatus status = vo_set_combine(left, right, left, VO_SET_UNION);
        fail_at = 0;
        if (status == VO_EMBED_OK) break;
        CHECK(status == VO_EMBED_NO_MEMORY && left->table == left_table);
        CHECK(left->count == 1 && right->count == 1);
        CHECK(first->weak_block->weak_count == 1 && second->weak_block->weak_count == 1);
        CHECK(live_count == before && live_bytes == before_bytes);
    }
    CHECK(failure < 32 && left->count == 2 && right->count == 1);
    CHECK(first->weak_block->weak_count == 1 && second->weak_block->weak_count == 2);
    vo_release_owner();
    CHECK(left->count == 1 && right->count == 0);
    vo_release_owner();
    CHECK(left->count == 0);
    vo_release_owner();
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
    return 0;
}
