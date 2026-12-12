#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "embedded identity stress failed at line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static size_t stress_released;

static void stress_release(VoObject *object) {
    (void)object;
    ++stress_released;
}

static const VoTypeInfo stress_type = {sizeof(VoObject), stress_release};

static VoObject *stress_add_root(VoValueMap *set) {
    VoOwner owner;
    VoObject *object = vo_new_owner(&owner, &stress_type);
    vo_map_entry_1 staged = {.key = object};
    uint8_t added;
    vo_set_require(vo_set_add_embedded(set, &staged.key, &staged.header, &owner, &added));
    if (!added)
        abort();
    return object;
}

static VoObject *stress_add_child(VoValueMap *map, VoObject *key) {
    VoWeakControl *weak = vo_weak_from_owner(key);
    vo_map_entry_3 staged = {.key = weak};
    VoOwner owner;
    VoObject *child = vo_new_owner(&owner, &stress_type);
    vo_map_require(vo_map_put_weak_embedded(map, &staged.header,
        offsetof(vo_map_entry_3, weak_entry), &weak, &owner, 0));
    if (weak)
        abort();
    return child;
}

static VoObject *stress_add_link(VoValueMap *map, VoObject *target) {
    VoOwner owner;
    VoObject *key = vo_new_owner(&owner, &stress_type);
    vo_map_entry_4 staged = {.key = key};
    VoWeakControl *weak = vo_weak_from_owner(target);
    vo_map_require(vo_map_put_embedded_key_weak(map, &staged.key, &staged.header,
        &owner, offsetof(vo_map_entry_4, value), &weak));
    if (weak)
        abort();
    return key;
}

static void stress_watch(VoValueMap *set, VoObject *object) {
    VoWeakControl *weak = vo_weak_from_owner(object);
    vo_map_entry_2 staged = {.key = weak};
    uint8_t added;
    vo_set_require(vo_set_add_weak(set, &staged.header,
        offsetof(vo_map_entry_2, weak_entry), &weak, &added));
    if (!added || weak)
        abort();
}

static int stress_nested_churn(void) {
    enum { ROUNDS = 4096 };
    VoOwner roots_owner, children_owner, links_owner, watched_owner;
    VoValueMap *roots = vo_map_new_owner(&roots_owner, &vo_map_type_1);
    VoValueMap *children = vo_map_new_owner(&children_owner, &vo_map_type_3);
    VoValueMap *links = vo_map_new_owner(&links_owner, &vo_map_type_4);
    VoValueMap *watched = vo_map_new_owner(&watched_owner, &vo_map_type_2);
    size_t baseline_blocks[3] = {0}, baseline_bytes[3] = {0};
    size_t released_before = stress_released;

    for (unsigned round = 0; round < ROUNDS; ++round) {
        unsigned mode = round % 3;
        VoObject *root = stress_add_root(roots);
        VoOwner nested_set_owner, nested_map_owner;
        VoValueMap *nested_set = vo_map_new_owner(&nested_set_owner, &vo_map_type_2);
        vo_link_child(root, &nested_set->header);
        vo_disarm_owner(&nested_set_owner);
        VoValueMap *nested_map = vo_map_new_owner(&nested_map_owner, &vo_map_type_3);
        vo_link_child(root, &nested_map->header);
        vo_disarm_owner(&nested_map_owner);
        VoObject *child = stress_add_child(children, root);
        VoObject *link = stress_add_link(links, child);
        stress_add_child(nested_map, link);
        stress_watch(nested_set, root);
        stress_watch(nested_set, child);
        stress_watch(nested_set, link);
        stress_watch(watched, root);
        stress_watch(watched, child);
        stress_watch(watched, link);
        CHECK(roots->count == 1 && children->count == 1 && links->count == 1 &&
              nested_set->count == 3 && nested_map->count == 1 && watched->count == 3);
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
        size_t attempts_before = allocation_attempts;
        if (mode == 0) {
            CHECK(vo_map_remove(roots, &root));
        } else if (mode == 1) {
            vo_map_clear(roots);
        } else {
            VoWeakControl *key = root->weak_block;
            CHECK(vo_map_remove(children, &key));
            CHECK(!children->count && !links->count && nested_map->count == 0 &&
                  nested_set->count == 1 && watched->count == 1);
            CHECK(vo_map_remove(roots, &root));
        }
        CHECK(allocation_attempts == attempts_before && !vo_pending_expirations);
        CHECK(!roots->count && !children->count && !links->count && !watched->count);
        CHECK(stress_released == released_before + (round + 1) * 4);
        if (round < 3) {
            baseline_blocks[mode] = live_blocks;
            baseline_bytes[mode] = live_bytes;
        }
        CHECK(live_blocks == baseline_blocks[mode] && live_bytes == baseline_bytes[mode]);
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
    }
    vo_release_owner();
    vo_release_owner();
    vo_release_owner();
    vo_release_owner();
    CHECK(!live_blocks && !live_bytes && !vo_owners);
    return 0;
}

static int stress_mixed_cascade(void) {
#ifdef VO4_RUNTIME_VALIDATE
    enum { DEPTH = 48 };
#else
    enum { DEPTH = 6000 };
#endif
    VoOwner children_owner, links_owner;
    VoValueMap *children = vo_map_new_owner(&children_owner, &vo_map_type_3);
    VoValueMap *links = vo_map_new_owner(&links_owner, &vo_map_type_4);
    size_t baseline_blocks = 0, baseline_bytes = 0;
    size_t released_before = stress_released;

    for (unsigned round = 0; round < 2; ++round) {
        VoOwner root_owner;
        VoObject *key = vo_new_owner(&root_owner, &stress_type);
        for (unsigned i = 0; i < DEPTH; ++i) {
            VoObject *child = stress_add_child(children, key);
            VoObject *link = stress_add_link(links, child);
            key = stress_add_child(children, link);
        }
        CHECK(children->count == DEPTH * 2 && links->count == DEPTH);
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
        size_t attempts_before = allocation_attempts;
        vo_release_owner();
        CHECK(allocation_attempts == attempts_before && !vo_pending_expirations);
        CHECK(!children->count && !links->count);
        CHECK(stress_released == released_before + (round + 1) * (DEPTH * 3 + 1));
        if (!round) {
            baseline_blocks = live_blocks;
            baseline_bytes = live_bytes;
        }
        CHECK(live_blocks == baseline_blocks && live_bytes == baseline_bytes);
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
    }
    vo_release_owner();
    vo_release_owner();
    CHECK(!live_blocks && !live_bytes && !vo_owners);
    return 0;
}

static int probe_embedded_identity_stress(void) {
    if (stress_nested_churn())
        return 1;
    return stress_mixed_cascade();
}
