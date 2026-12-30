#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "embedded identity stress failed at line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static size_t stress_released;

static void stress_release(MeoObject *object) {
    (void)object;
    ++stress_released;
}

static const MeoTypeInfo stress_type = {sizeof(MeoObject), stress_release};

static MeoObject *stress_add_root(MeoValueMap *set) {
    MeoOwner owner;
    MeoObject *object = meo_new_owner(&owner, &stress_type);
    meo_map_entry_1 staged = {.key = object};
    uint8_t added;
    meo_set_require(meo_set_add_embedded(set, &staged.key, &staged.header, &owner, &added));
    if (!added)
        abort();
    return object;
}

static MeoObject *stress_add_child(MeoValueMap *map, MeoObject *key) {
    MeoWeakControl *weak = meo_weak_from_owner(key);
    meo_map_entry_3 staged = {.key = weak};
    MeoOwner owner;
    MeoObject *child = meo_new_owner(&owner, &stress_type);
    meo_map_require(meo_map_put_weak_embedded(map, &staged.header,
        offsetof(meo_map_entry_3, weak_entry), &weak, &owner, 0));
    if (weak)
        abort();
    return child;
}

static MeoObject *stress_add_link(MeoValueMap *map, MeoObject *target) {
    MeoOwner owner;
    MeoObject *key = meo_new_owner(&owner, &stress_type);
    meo_map_entry_4 staged = {.key = key};
    MeoWeakControl *weak = meo_weak_from_owner(target);
    meo_map_require(meo_map_put_embedded_key_weak(map, &staged.key, &staged.header,
        &owner, offsetof(meo_map_entry_4, value), &weak));
    if (weak)
        abort();
    return key;
}

static void stress_watch(MeoValueMap *set, MeoObject *object) {
    MeoWeakControl *weak = meo_weak_from_owner(object);
    meo_map_entry_2 staged = {.key = weak};
    uint8_t added;
    meo_set_require(meo_set_add_weak(set, &staged.header,
        offsetof(meo_map_entry_2, weak_entry), &weak, &added));
    if (!added || weak)
        abort();
}

static int stress_nested_churn(void) {
    enum { ROUNDS = 4096 };
    MeoOwner roots_owner, children_owner, links_owner, watched_owner;
    MeoValueMap *roots = meo_map_new_owner(&roots_owner, &meo_map_type_1);
    MeoValueMap *children = meo_map_new_owner(&children_owner, &meo_map_type_3);
    MeoValueMap *links = meo_map_new_owner(&links_owner, &meo_map_type_4);
    MeoValueMap *watched = meo_map_new_owner(&watched_owner, &meo_map_type_2);
    size_t baseline_blocks[3] = {0}, baseline_bytes[3] = {0};
    size_t released_before = stress_released;

    for (unsigned round = 0; round < ROUNDS; ++round) {
        unsigned mode = round % 3;
        MeoObject *root = stress_add_root(roots);
        MeoOwner nested_set_owner, nested_map_owner;
        MeoValueMap *nested_set = meo_map_new_owner(&nested_set_owner, &meo_map_type_2);
        meo_link_child(root, &nested_set->header);
        meo_disarm_owner(&nested_set_owner);
        MeoValueMap *nested_map = meo_map_new_owner(&nested_map_owner, &meo_map_type_3);
        meo_link_child(root, &nested_map->header);
        meo_disarm_owner(&nested_map_owner);
        MeoObject *child = stress_add_child(children, root);
        MeoObject *link = stress_add_link(links, child);
        stress_add_child(nested_map, link);
        stress_watch(nested_set, root);
        stress_watch(nested_set, child);
        stress_watch(nested_set, link);
        stress_watch(watched, root);
        stress_watch(watched, child);
        stress_watch(watched, link);
        CHECK(roots->count == 1 && children->count == 1 && links->count == 1 &&
              nested_set->count == 3 && nested_map->count == 1 && watched->count == 3);
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
        size_t attempts_before = allocation_attempts;
        if (mode == 0) {
            CHECK(meo_map_remove(roots, &root));
        } else if (mode == 1) {
            meo_map_clear(roots);
        } else {
            MeoWeakControl *key = root->weak_block;
            CHECK(meo_map_remove(children, &key));
            CHECK(!children->count && !links->count && nested_map->count == 0 &&
                  nested_set->count == 1 && watched->count == 1);
            CHECK(meo_map_remove(roots, &root));
        }
        CHECK(allocation_attempts == attempts_before && !meo_pending_expirations);
        CHECK(!roots->count && !children->count && !links->count && !watched->count);
        CHECK(stress_released == released_before + (round + 1) * 4);
        if (round < 3) {
            baseline_blocks[mode] = live_blocks;
            baseline_bytes[mode] = live_bytes;
        }
        CHECK(live_blocks == baseline_blocks[mode] && live_bytes == baseline_bytes[mode]);
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
    }
    meo_release_owner();
    meo_release_owner();
    meo_release_owner();
    meo_release_owner();
    CHECK(!live_blocks && !live_bytes && !meo_owners);
    return 0;
}

static int stress_mixed_cascade(void) {
#ifdef MEO_RUNTIME_VALIDATE
    enum { DEPTH = 48 };
#else
    enum { DEPTH = 6000 };
#endif
    MeoOwner children_owner, links_owner;
    MeoValueMap *children = meo_map_new_owner(&children_owner, &meo_map_type_3);
    MeoValueMap *links = meo_map_new_owner(&links_owner, &meo_map_type_4);
    size_t baseline_blocks = 0, baseline_bytes = 0;
    size_t released_before = stress_released;

    for (unsigned round = 0; round < 2; ++round) {
        MeoOwner root_owner;
        MeoObject *key = meo_new_owner(&root_owner, &stress_type);
        for (unsigned i = 0; i < DEPTH; ++i) {
            MeoObject *child = stress_add_child(children, key);
            MeoObject *link = stress_add_link(links, child);
            key = stress_add_child(children, link);
        }
        CHECK(children->count == DEPTH * 2 && links->count == DEPTH);
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
        size_t attempts_before = allocation_attempts;
        meo_release_owner();
        CHECK(allocation_attempts == attempts_before && !meo_pending_expirations);
        CHECK(!children->count && !links->count);
        CHECK(stress_released == released_before + (round + 1) * (DEPTH * 3 + 1));
        if (!round) {
            baseline_blocks = live_blocks;
            baseline_bytes = live_bytes;
        }
        CHECK(live_blocks == baseline_blocks && live_bytes == baseline_bytes);
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
    }
    meo_release_owner();
    meo_release_owner();
    CHECK(!live_blocks && !live_bytes && !meo_owners);
    return 0;
}

static int probe_embedded_identity_stress(void) {
    if (stress_nested_churn())
        return 1;
    return stress_mixed_cascade();
}
