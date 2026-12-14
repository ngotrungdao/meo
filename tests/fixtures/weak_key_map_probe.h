#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "weak key map runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static vo_map_entry_1 weak_key_stage(VoObject *target, const char *value) {
    vo_map_entry_1 staged = {0};
    staged.key = vo_weak_from_owner(target);
    vo_string_append(&staged.value, vo_string_literal(value));
    return staged;
}

static unsigned cascade_releases;

static void release_cascade_value(VoObject *object) {
    (void)object;
    ++cascade_releases;
}

static void install_cascade_entry(VoValueMap *map, VoObject *key, VoObject *child) {
    vo_map_entry_1 staged = weak_key_stage(key, "cascade");
    staged.header.owned = child;
    VoWeakControl *weak = staged.key;
    CHECK(vo_map_put_weak_key(map, &staged.header, 1, offsetof(vo_map_entry_1, weak_entry), &weak) == VO_EMBED_OK);
    CHECK(!weak);
    vo_link_child(&map->header, child);
}

static void probe_cascade_traversal(void) {
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    static const VoTypeInfo value_type = {sizeof(VoObject), release_cascade_value};
    VoOwner root_owner, map_owner, list_owner;
    VoObject *root = vo_new_owner(&root_owner, &target_type);
    VoValueMap *map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    vo_link_child(root, &map->header);
    vo_disarm_owner(&map_owner);
    VoObject *key = vo_allocate_object(&target_type);
    VoObject *value = vo_allocate_object(&value_type);
    CHECK(key && value);
    vo_link_child(root, key);
    VoEmbeddedList *list = vo_list_new_owner(&list_owner, &value_type);
    vo_link_child(value, &list->header);
    vo_disarm_owner(&list_owner);
    CHECK(vo_list_append(list, NULL) == VO_EMBED_OK);
    CHECK(vo_list_append(list, NULL) == VO_EMBED_OK);
    install_cascade_entry(map, key, value);
    unsigned before = cascade_releases;
    vo_release_owner();
    CHECK(cascade_releases == before + 3 && live_count == 0 && !vo_owners);

    VoObject *external = vo_new_owner(&root_owner, &target_type);
    map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    VoObject *first = vo_allocate_object(&value_type);
    VoObject *nested_key = vo_allocate_object(&target_type);
    VoObject *second = vo_allocate_object(&value_type);
    CHECK(first && nested_key && second);
    vo_link_child(first, nested_key);
    install_cascade_entry(map, external, first);
    install_cascade_entry(map, nested_key, second);
    before = cascade_releases;
    vo_map_clear(map);
    CHECK(cascade_releases == before + 2 && !map->count && !external->weak_block);
    CHECK(live_count == 2);
    vo_release_owner();
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);

    map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    value = vo_allocate_object(&value_type);
    key = vo_allocate_object(&target_type);
    CHECK(value && key);
    vo_link_child(value, key);
    install_cascade_entry(map, key, value);
    before = cascade_releases;
    vo_map_clear(map);
    CHECK(cascade_releases == before + 1 && !map->count && live_count == 1);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);

    map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    list = vo_list_new_owner(&list_owner, &target_type);
    CHECK(vo_list_append(list, NULL) == VO_EMBED_OK);
    key = list->items[0];
    install_cascade_entry(map, key, &list->header);
    vo_disarm_owner(&list_owner);
    CHECK(vo_list_clear(list) == VO_EMBED_OK);
    CHECK(!map->count && live_count == 2);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);

    map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    value = vo_allocate_object(&value_type);
    key = vo_allocate_object(&target_type);
    CHECK(value && key);
    vo_link_child(value, key);
    install_cascade_entry(map, key, value);
    before = cascade_releases;
    vo_destroy_subtree(key);
    CHECK(cascade_releases == before + 1 && !map->count && live_count == 2);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
}

static void probe_reentrant_expiration(void) {
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    static const VoTypeInfo value_type = {sizeof(VoObject), release_cascade_value};
    VoOwner first_owner, second_owner, target_owner;
    VoValueMap *first = vo_map_new_owner(&first_owner, &vo_map_type_1);
    VoValueMap *second = vo_map_new_owner(&second_owner, &vo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 1024; ++i) {
        VoObject *target = vo_new_owner(&target_owner, &target_type);
        VoObject *first_value = vo_allocate_object(&value_type);
        VoObject *second_value = vo_allocate_object(&value_type);
        CHECK(first_value && second_value);
        vo_map_entry_1 other = weak_key_stage(target, "other");
        VoWeakControl *weak = other.key;
        CHECK(vo_map_put_weak_key(second, &other.header, 1, offsetof(vo_map_entry_1, weak_entry), &weak) == VO_EMBED_OK);
        CHECK(!weak);
        install_cascade_entry(second, first_value, second_value);
        install_cascade_entry(first, target, first_value);
        unsigned before = cascade_releases;
        unsigned allocations_before = attempts;
        fail_at = attempts + 1;
        vo_release_owner();
        fail_at = 0;
        CHECK(attempts == allocations_before);
        CHECK(cascade_releases == before + 2);
        CHECK(first->count == 0 && second->count == 0);
        CHECK(live_count == 4);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
        #ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
        #endif
    }

    VoObject *target = vo_new_owner(&target_owner, &target_type);
    VoObject *value = vo_allocate_object(&value_type);
    CHECK(value);
    VoOwner inner_owner;
    VoValueMap *inner = vo_map_new_owner(&inner_owner, &vo_map_type_1);
    vo_link_child(value, &inner->header);
    vo_disarm_owner(&inner_owner);
    VoObject *inner_value = vo_allocate_object(&value_type);
    CHECK(inner_value);
    install_cascade_entry(inner, target, inner_value);
    install_cascade_entry(first, target, value);
    unsigned before = cascade_releases;
    vo_release_owner();
    CHECK(cascade_releases == before + 2);
    CHECK(first->count == 0 && second->count == 0 && live_count == 4 && live_bytes == empty_bytes);
    #ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(1);
    #endif
    vo_release_owner();
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);

    target = vo_new_owner(&target_owner, &target_type);
    VoValueMap *short_map = vo_map_new_owner(&first_owner, &vo_map_type_1);
    value = vo_allocate_object(&value_type);
    CHECK(value);
    install_cascade_entry(short_map, target, value);
    VoWeakControl *weak = vo_weak_from_owner(value);
    before = cascade_releases;
    vo_release_owner();
    CHECK(cascade_releases == before + 1 && !vo_weak_target(weak) && target->weak_block == NULL);
    vo_weak_release(weak);
    CHECK(live_count == 1);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
}

static void probe_weak_embedded_commit(void) {
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    static const VoTypeInfo value_type = {sizeof(VoObject), release_cascade_value};
    const size_t offset = offsetof(vo_map_entry_1, weak_entry);
    VoOwner map_owner, targets_owner[5], child_owner;
    VoValueMap *map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    VoObject *targets[5];
    for (size_t i = 0; i < 5; ++i)
        targets[i] = vo_new_owner(&targets_owner[i], &target_type);
    unsigned released_before = cascade_releases;
    for (size_t i = 0; i < 4; ++i) {
        vo_map_entry_1 staged = {0};
        staged.key = vo_weak_from_owner(targets[i]);
        VoWeakControl *weak = staged.key;
        vo_new_owner(&child_owner, &value_type);
        CHECK(vo_map_put_weak_embedded(map, &staged.header, offset, &weak, &child_owner, 0) == VO_EMBED_OK);
        CHECK(!weak && vo_owners == &targets_owner[4]);
    }
    CHECK(map->count == 4 && map->capacity == 8);
    VoWeakControl *old_key = targets[0]->weak_block;
    VoObject *old = vo_map_at(map, &old_key)->owned;
    VoWeakControl *old_weak = vo_weak_from_owner(old);
    vo_map_entry_1 replacement = {0};
    replacement.key = vo_weak_from_owner(targets[0]);
    VoWeakControl *replacement_key = replacement.key;
    VoObject *replacement_value = vo_new_owner(&child_owner, &value_type);
    size_t before = live_count, before_bytes = live_bytes;
    fail_at = attempts + 1;
    CHECK(vo_map_put_weak_embedded(map, &replacement.header, offset, &replacement_key, &child_owner, 1) == VO_EMBED_NO_MEMORY);
    fail_at = 0;
    CHECK(replacement_key && vo_owners == &child_owner && live_count == before && live_bytes == before_bytes);
    CHECK(vo_map_at(map, &replacement_key)->owned == old && vo_weak_target(old_weak) == old);
    CHECK(vo_map_put_weak_embedded(map, &replacement.header, offset, &replacement_key, &child_owner, 1) == VO_EMBED_OK);
    CHECK(!replacement_key && vo_owners == &targets_owner[4] && !vo_weak_target(old_weak));
    CHECK(vo_map_at(map, &old_key)->owned == replacement_value);
    vo_weak_release(old_weak);

    vo_map_entry_1 fifth = {0};
    fifth.key = vo_weak_from_owner(targets[4]);
    VoWeakControl *fifth_key = fifth.key;
    vo_new_owner(&child_owner, &value_type);
    VoMapEntry **table = map->table;
    before = live_count;
    before_bytes = live_bytes;
    for (unsigned failure = 1; failure <= 3; ++failure) {
        fail_at = attempts + failure;
        CHECK(vo_map_put_weak_embedded(map, &fifth.header, offset, &fifth_key, &child_owner, 0) == VO_EMBED_NO_MEMORY);
        fail_at = 0;
        CHECK(fifth_key && vo_owners == &child_owner && live_count == before && live_bytes == before_bytes);
        CHECK(map->table == table && map->count == 4 && !vo_map_at(map, &fifth_key));
    }
    CHECK(vo_map_put_weak_embedded(map, &fifth.header, offset, &fifth_key, &child_owner, 0) == VO_EMBED_OK);
    CHECK(!fifth_key && map->count == 5 && map->capacity == 16);

    VoOwner temporary_owner;
    VoObject *temporary = vo_new_owner(&temporary_owner, &target_type);
    VoWeakControl *expired_key = vo_weak_from_owner(temporary);
    vo_release_owner();
    vo_map_entry_1 expired = {0};
    expired.key = expired_key;
    vo_new_owner(&child_owner, &value_type);
    before = live_count;
    CHECK(vo_map_put_weak_embedded(map, &expired.header, offset, &expired_key, &child_owner, 0) == VO_EMBED_INVALID_WEAK);
    CHECK(expired_key && vo_owners == &child_owner && live_count == before && map->count == 5);
    vo_release_owner();
    vo_weak_release(expired_key);

    for (size_t i = 0; i < 5; ++i)
        vo_release_owner();
    CHECK(!map->count && cascade_releases == released_before + 7);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
}

static void probe_weak_embedded_churn(void) {
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    static const VoTypeInfo value_type = {sizeof(VoObject), release_cascade_value};
    VoOwner map_owner, target_owner, child_owner;
    VoValueMap *map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    size_t empty_bytes = 0;
    unsigned released_before = cascade_releases;
    for (unsigned i = 0; i < 4096; ++i) {
        VoObject *target = vo_new_owner(&target_owner, &target_type);
        vo_map_entry_1 staged = {0};
        staged.key = vo_weak_from_owner(target);
        VoWeakControl *weak = staged.key;
        vo_new_owner(&child_owner, &value_type);
        CHECK(vo_map_put_weak_embedded(map, &staged.header, offsetof(vo_map_entry_1, weak_entry),
                                      &weak, &child_owner, 0) == VO_EMBED_OK);
        CHECK(!weak && map->count == 1);
        unsigned allocations_before = attempts;
        vo_release_owner();
        CHECK(attempts == allocations_before && !map->count && map->capacity == 8);
        CHECK(live_count == 2 && cascade_releases == released_before + i + 1);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
}

typedef struct {
    VoWeakControl *weak;
    int alive;
    int child;
} WeakEmbeddedModelNode;

static unsigned weak_embedded_random(unsigned *state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static unsigned weak_embedded_expire_model(WeakEmbeddedModelNode *nodes, int index) {
    unsigned released = 0;
    while (index >= 0) {
        int next = nodes[index].child;
        CHECK(nodes[index].alive);
        nodes[index].alive = 0;
        nodes[index].child = -1;
        if (index >= 4) ++released;
        index = next;
    }
    return released;
}

static void weak_embedded_check_model(VoValueMap *map, WeakEmbeddedModelNode *nodes) {
    size_t entries = 0;
    for (int i = 0; i < 64; ++i) {
        if (!nodes[i].weak) continue;
        VoObject *object = vo_weak_target(nodes[i].weak);
        CHECK((object != NULL) == nodes[i].alive);
        if (nodes[i].alive) {
            VoMapEntry *entry = vo_map_at(map, &nodes[i].weak);
            if (nodes[i].child < 0) {
                CHECK(!entry);
            } else {
                CHECK(entry && nodes[nodes[i].child].alive);
                CHECK(entry->owned == vo_weak_target(nodes[nodes[i].child].weak));
                ++entries;
            }
        } else {
            vo_weak_release(nodes[i].weak);
            nodes[i].weak = NULL;
        }
    }
    CHECK(map->count == entries);
    CHECK(map->capacity <= 128);
    #ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(1);
    #endif
}

static void probe_weak_embedded_randomized(void) {
    static const VoTypeInfo root_type = {sizeof(VoObject)};
    static const VoTypeInfo value_type = {sizeof(VoObject), release_cascade_value};
    static const unsigned seeds[] = {1, 17, 103, 20261210, 2147483646};
    VoOwner map_owner;
    VoValueMap *map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    size_t empty_bytes = live_bytes;
    unsigned operations[5] = {0};
    unsigned long_cascades = 0;

    for (size_t seed_index = 0; seed_index < sizeof(seeds) / sizeof(seeds[0]); ++seed_index) {
        unsigned random = seeds[seed_index];
        for (unsigned round = 0; round < 12; ++round) {
            WeakEmbeddedModelNode nodes[64] = {0};
            VoOwner weak_owners[64];
            for (int i = 0; i < 64; ++i)
                vo_track_weak(&weak_owners[i], &nodes[i].weak);
            VoOwner root_owner;
            VoObject *root = vo_new_owner(&root_owner, &root_type);
            for (int i = 0; i < 4; ++i) {
                VoObject *key = vo_allocate_object(&root_type);
                CHECK(key);
                vo_link_child(root, key);
                nodes[i].weak = vo_weak_from_owner(key);
                nodes[i].alive = 1;
                nodes[i].child = -1;
            }
            for (unsigned step = 0; step < 256; ++step) {
                unsigned choice = weak_embedded_random(&random) % 100;
                int selected = -1, available = -1;
                unsigned candidates = 0;
                for (int i = 0; i < 64; ++i) {
                    if (i >= 4 && !nodes[i].weak && available < 0) available = i;
                    if (!nodes[i].alive) continue;
                    int eligible = choice < 55 ? nodes[i].child < 0 :
                                   choice < 90 ? nodes[i].child >= 0 :
                                   choice < 95 ? i < 4 : 0;
                    if (eligible && weak_embedded_random(&random) % ++candidates == 0)
                        selected = i;
                }
                unsigned before = cascade_releases, expected_releases = 0;
                if (choice < 75 && selected >= 0 && available >= 0) {
                    int replacing = choice >= 55;
                    VoObject *key = vo_weak_target(nodes[selected].weak);
                    vo_map_entry_1 staged = {0};
                    staged.key = vo_weak_from_owner(key);
                    VoWeakControl *weak = staged.key;
                    VoOwner child_owner;
                    VoObject *child = vo_new_owner(&child_owner, &value_type);
                    VoWeakControl *child_weak = vo_weak_from_owner(child);
                    if (replacing)
                        expected_releases = weak_embedded_expire_model(nodes, nodes[selected].child);
                    CHECK(vo_map_put_weak_embedded(map, &staged.header, offsetof(vo_map_entry_1, weak_entry),
                                                  &weak, &child_owner, replacing) == VO_EMBED_OK);
                    CHECK(!weak);
                    nodes[available].weak = child_weak;
                    nodes[available].alive = 1;
                    nodes[available].child = -1;
                    nodes[selected].child = available;
                    ++operations[replacing ? 1 : 0];
                } else if (choice < 90 && choice >= 75 && selected >= 0) {
                    expected_releases = weak_embedded_expire_model(nodes, nodes[selected].child);
                    nodes[selected].child = -1;
                    CHECK(vo_map_remove(map, &nodes[selected].weak));
                    ++operations[2];
                } else if (choice < 95 && choice >= 90 && selected >= 0) {
                    VoObject *key = vo_weak_target(nodes[selected].weak);
                    expected_releases = weak_embedded_expire_model(nodes, selected);
                    vo_destroy_subtree(key);
                    ++operations[3];
                } else if (choice >= 95) {
                    for (int i = 0; i < 4; ++i) {
                        if (nodes[i].alive && nodes[i].child >= 0) {
                            expected_releases += weak_embedded_expire_model(nodes, nodes[i].child);
                            nodes[i].child = -1;
                        }
                    }
                    vo_map_clear(map);
                    ++operations[4];
                }
                if (expected_releases >= 2) ++long_cascades;
                CHECK(cascade_releases == before + expected_releases);
                weak_embedded_check_model(map, nodes);
            }
            unsigned before = cascade_releases, expected_releases = 0;
            for (int i = 0; i < 4; ++i)
                if (nodes[i].alive) expected_releases += weak_embedded_expire_model(nodes, i);
            vo_release_owner();
            CHECK(cascade_releases == before + expected_releases);
            weak_embedded_check_model(map, nodes);
            for (int i = 0; i < 64; ++i) vo_release_owner();
            vo_map_clear(map);
            CHECK(live_count == 1 && live_bytes == empty_bytes);
        }
    }
    for (int i = 0; i < 5; ++i) CHECK(operations[i] > 0);
    CHECK(long_cascades > 0);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
}

static int probe_weak_key_map(void) {
    probe_reentrant_expiration();
    probe_cascade_traversal();
    probe_weak_embedded_commit();
    probe_weak_embedded_churn();
    probe_weak_embedded_randomized();
    static const VoTypeInfo target_type = {sizeof(VoObject)};
    const size_t offset = offsetof(vo_map_entry_1, weak_entry);
    VoOwner map_owner, target_owner;
    VoValueMap *map = vo_map_new_owner(&map_owner, &vo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        VoObject *target = vo_new_owner(&target_owner, &target_type);
        vo_map_entry_1 staged = weak_key_stage(target, "dynamic value");
        VoWeakControl *weak = staged.key;
        CHECK(vo_map_put_weak_key(map, &staged.header, 0, offset, &weak) == VO_EMBED_OK && !weak);
        CHECK(map->count == 1 && map->capacity == 8 && target->weak_block->weak_count == 1);
        vo_release_owner();
        CHECK(map->count == 0 && map->capacity == 8 && live_count == 2);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }

    VoOwner owners[5];
    VoObject *targets[5];
    for (size_t i = 0; i < 4; ++i) {
        targets[i] = vo_new_owner(&owners[i], &target_type);
        vo_map_entry_1 staged = weak_key_stage(targets[i], "original");
        VoWeakControl *weak = staged.key;
        CHECK(vo_map_put_weak_key(map, &staged.header, 0, offset, &weak) == VO_EMBED_OK && !weak);
    }
    CHECK(map->count == 4 && map->capacity == 8);
    vo_map_entry_1 update = weak_key_stage(targets[0], "replacement");
    VoWeakControl *update_weak = update.key;
    size_t before = live_count, before_bytes = live_bytes;
    fail_at = attempts + 1;
    CHECK(vo_map_put_weak_key(map, &update.header, 0, offset, &update_weak) == VO_EMBED_NO_MEMORY);
    fail_at = 0;
    CHECK(update_weak && live_count == before && live_bytes == before_bytes);
    CHECK(vo_string_equal(((vo_map_entry_1 *)vo_map_at(map, &update_weak))->value, vo_string_literal("original")));
    CHECK(vo_map_put_weak_key(map, &update.header, 0, offset, &update_weak) == VO_EMBED_OK && !update_weak);
    VoWeakControl *key = targets[0]->weak_block;
    CHECK(vo_string_equal(((vo_map_entry_1 *)vo_map_at(map, &key))->value, vo_string_literal("replacement")));
    CHECK(targets[0]->weak_block->weak_count == 1 && map->count == 4);

    targets[4] = vo_new_owner(&owners[4], &target_type);
    vo_map_entry_1 fifth = weak_key_stage(targets[4], "fifth");
    VoWeakControl *fifth_weak = fifth.key;
    before = live_count;
    before_bytes = live_bytes;
    VoMapEntry **table = map->table;
    for (unsigned failure = 1; failure <= 3; ++failure) {
        fail_at = attempts + failure;
        CHECK(vo_map_put_weak_key(map, &fifth.header, 0, offset, &fifth_weak) == VO_EMBED_NO_MEMORY);
        fail_at = 0;
        CHECK(fifth_weak && map->table == table && map->count == 4 && map->capacity == 8);
        CHECK(live_count == before && live_bytes == before_bytes && !vo_map_at(map, &fifth_weak));
    }
    CHECK(vo_map_put_weak_key(map, &fifth.header, 0, offset, &fifth_weak) == VO_EMBED_OK && !fifth_weak);
    CHECK(map->count == 5 && map->capacity == 16);
    for (size_t i = 0; i < 5; ++i)
        vo_release_owner();
    CHECK(map->count == 0 && live_count == 2);
    vo_release_owner();
    CHECK(live_count == 0 && !vo_owners);
    return 0;
}
