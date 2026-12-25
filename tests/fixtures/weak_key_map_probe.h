#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "weak key map runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

static meo_map_entry_1 weak_key_stage(MeoObject *target, const char *value) {
    meo_map_entry_1 staged = {0};
    staged.key = meo_weak_from_owner(target);
    meo_string_append(&staged.value, meo_string_literal(value));
    return staged;
}

static unsigned cascade_releases;

static void release_cascade_value(MeoObject *object) {
    (void)object;
    ++cascade_releases;
}

static void install_cascade_entry(MeoValueMap *map, MeoObject *key, MeoObject *child) {
    meo_map_entry_1 staged = weak_key_stage(key, "cascade");
    staged.header.owned = child;
    MeoWeakControl *weak = staged.key;
    CHECK(meo_map_put_weak_key(map, &staged.header, 1, offsetof(meo_map_entry_1, weak_entry), &weak) == MEO_EMBED_OK);
    CHECK(!weak);
    meo_link_child(&map->header, child);
}

static void probe_cascade_traversal(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_cascade_value};
    MeoOwner root_owner, map_owner, list_owner;
    MeoObject *root = meo_new_owner(&root_owner, &target_type);
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    meo_link_child(root, &map->header);
    meo_disarm_owner(&map_owner);
    MeoObject *key = meo_allocate_object(&target_type);
    MeoObject *value = meo_allocate_object(&value_type);
    CHECK(key && value);
    meo_link_child(root, key);
    MeoEmbeddedList *list = meo_list_new_owner(&list_owner, &value_type);
    meo_link_child(value, &list->header);
    meo_disarm_owner(&list_owner);
    CHECK(meo_list_append(list, NULL) == MEO_EMBED_OK);
    CHECK(meo_list_append(list, NULL) == MEO_EMBED_OK);
    install_cascade_entry(map, key, value);
    unsigned before = cascade_releases;
    meo_release_owner();
    CHECK(cascade_releases == before + 3 && live_count == 0 && !meo_owners);

    MeoObject *external = meo_new_owner(&root_owner, &target_type);
    map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    MeoObject *first = meo_allocate_object(&value_type);
    MeoObject *nested_key = meo_allocate_object(&target_type);
    MeoObject *second = meo_allocate_object(&value_type);
    CHECK(first && nested_key && second);
    meo_link_child(first, nested_key);
    install_cascade_entry(map, external, first);
    install_cascade_entry(map, nested_key, second);
    before = cascade_releases;
    meo_map_clear(map);
    CHECK(cascade_releases == before + 2 && !map->count && !external->weak_block);
    CHECK(live_count == 2);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);

    map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    value = meo_allocate_object(&value_type);
    key = meo_allocate_object(&target_type);
    CHECK(value && key);
    meo_link_child(value, key);
    install_cascade_entry(map, key, value);
    before = cascade_releases;
    meo_map_clear(map);
    CHECK(cascade_releases == before + 1 && !map->count && live_count == 1);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);

    map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    list = meo_list_new_owner(&list_owner, &target_type);
    CHECK(meo_list_append(list, NULL) == MEO_EMBED_OK);
    key = list->items[0];
    install_cascade_entry(map, key, &list->header);
    meo_disarm_owner(&list_owner);
    CHECK(meo_list_clear(list) == MEO_EMBED_OK);
    CHECK(!map->count && live_count == 2);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);

    map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    value = meo_allocate_object(&value_type);
    key = meo_allocate_object(&target_type);
    CHECK(value && key);
    meo_link_child(value, key);
    install_cascade_entry(map, key, value);
    before = cascade_releases;
    meo_destroy_subtree(key);
    CHECK(cascade_releases == before + 1 && !map->count && live_count == 2);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_reentrant_expiration(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_cascade_value};
    MeoOwner first_owner, second_owner, target_owner;
    MeoValueMap *first = meo_map_new_owner(&first_owner, &meo_map_type_1);
    MeoValueMap *second = meo_map_new_owner(&second_owner, &meo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 1024; ++i) {
        MeoObject *target = meo_new_owner(&target_owner, &target_type);
        MeoObject *first_value = meo_allocate_object(&value_type);
        MeoObject *second_value = meo_allocate_object(&value_type);
        CHECK(first_value && second_value);
        meo_map_entry_1 other = weak_key_stage(target, "other");
        MeoWeakControl *weak = other.key;
        CHECK(meo_map_put_weak_key(second, &other.header, 1, offsetof(meo_map_entry_1, weak_entry), &weak) == MEO_EMBED_OK);
        CHECK(!weak);
        install_cascade_entry(second, first_value, second_value);
        install_cascade_entry(first, target, first_value);
        unsigned before = cascade_releases;
        unsigned allocations_before = attempts;
        fail_at = attempts + 1;
        meo_release_owner();
        fail_at = 0;
        CHECK(attempts == allocations_before);
        CHECK(cascade_releases == before + 2);
        CHECK(first->count == 0 && second->count == 0);
        CHECK(live_count == 4);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
        #ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
        #endif
    }

    MeoObject *target = meo_new_owner(&target_owner, &target_type);
    MeoObject *value = meo_allocate_object(&value_type);
    CHECK(value);
    MeoOwner inner_owner;
    MeoValueMap *inner = meo_map_new_owner(&inner_owner, &meo_map_type_1);
    meo_link_child(value, &inner->header);
    meo_disarm_owner(&inner_owner);
    MeoObject *inner_value = meo_allocate_object(&value_type);
    CHECK(inner_value);
    install_cascade_entry(inner, target, inner_value);
    install_cascade_entry(first, target, value);
    unsigned before = cascade_releases;
    meo_release_owner();
    CHECK(cascade_releases == before + 2);
    CHECK(first->count == 0 && second->count == 0 && live_count == 4 && live_bytes == empty_bytes);
    #ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
    #endif
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);

    target = meo_new_owner(&target_owner, &target_type);
    MeoValueMap *short_map = meo_map_new_owner(&first_owner, &meo_map_type_1);
    value = meo_allocate_object(&value_type);
    CHECK(value);
    install_cascade_entry(short_map, target, value);
    MeoWeakControl *weak = meo_weak_from_owner(value);
    before = cascade_releases;
    meo_release_owner();
    CHECK(cascade_releases == before + 1 && !meo_weak_target(weak) && target->weak_block == NULL);
    meo_weak_release(weak);
    CHECK(live_count == 1);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_weak_embedded_commit(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_cascade_value};
    const size_t offset = offsetof(meo_map_entry_1, weak_entry);
    MeoOwner map_owner, targets_owner[5], child_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    MeoObject *targets[5];
    for (size_t i = 0; i < 5; ++i)
        targets[i] = meo_new_owner(&targets_owner[i], &target_type);
    unsigned released_before = cascade_releases;
    for (size_t i = 0; i < 4; ++i) {
        meo_map_entry_1 staged = {0};
        staged.key = meo_weak_from_owner(targets[i]);
        MeoWeakControl *weak = staged.key;
        meo_new_owner(&child_owner, &value_type);
        CHECK(meo_map_put_weak_embedded(map, &staged.header, offset, &weak, &child_owner, 0) == MEO_EMBED_OK);
        CHECK(!weak && meo_owners == &targets_owner[4]);
    }
    CHECK(map->count == 4 && map->capacity == 8);
    MeoWeakControl *old_key = targets[0]->weak_block;
    MeoObject *old = meo_map_at(map, &old_key)->owned;
    MeoWeakControl *old_weak = meo_weak_from_owner(old);
    meo_map_entry_1 replacement = {0};
    replacement.key = meo_weak_from_owner(targets[0]);
    MeoWeakControl *replacement_key = replacement.key;
    MeoObject *replacement_value = meo_new_owner(&child_owner, &value_type);
    size_t before = live_count, before_bytes = live_bytes;
    fail_at = attempts + 1;
    CHECK(meo_map_put_weak_embedded(map, &replacement.header, offset, &replacement_key, &child_owner, 1) == MEO_EMBED_NO_MEMORY);
    fail_at = 0;
    CHECK(replacement_key && meo_owners == &child_owner && live_count == before && live_bytes == before_bytes);
    CHECK(meo_map_at(map, &replacement_key)->owned == old && meo_weak_target(old_weak) == old);
    CHECK(meo_map_put_weak_embedded(map, &replacement.header, offset, &replacement_key, &child_owner, 1) == MEO_EMBED_OK);
    CHECK(!replacement_key && meo_owners == &targets_owner[4] && !meo_weak_target(old_weak));
    CHECK(meo_map_at(map, &old_key)->owned == replacement_value);
    meo_weak_release(old_weak);

    meo_map_entry_1 fifth = {0};
    fifth.key = meo_weak_from_owner(targets[4]);
    MeoWeakControl *fifth_key = fifth.key;
    meo_new_owner(&child_owner, &value_type);
    MeoMapEntry **table = map->table;
    before = live_count;
    before_bytes = live_bytes;
    for (unsigned failure = 1; failure <= 3; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_map_put_weak_embedded(map, &fifth.header, offset, &fifth_key, &child_owner, 0) == MEO_EMBED_NO_MEMORY);
        fail_at = 0;
        CHECK(fifth_key && meo_owners == &child_owner && live_count == before && live_bytes == before_bytes);
        CHECK(map->table == table && map->count == 4 && !meo_map_at(map, &fifth_key));
    }
    CHECK(meo_map_put_weak_embedded(map, &fifth.header, offset, &fifth_key, &child_owner, 0) == MEO_EMBED_OK);
    CHECK(!fifth_key && map->count == 5 && map->capacity == 16);

    MeoOwner temporary_owner;
    MeoObject *temporary = meo_new_owner(&temporary_owner, &target_type);
    MeoWeakControl *expired_key = meo_weak_from_owner(temporary);
    meo_release_owner();
    meo_map_entry_1 expired = {0};
    expired.key = expired_key;
    meo_new_owner(&child_owner, &value_type);
    before = live_count;
    CHECK(meo_map_put_weak_embedded(map, &expired.header, offset, &expired_key, &child_owner, 0) == MEO_EMBED_INVALID_WEAK);
    CHECK(expired_key && meo_owners == &child_owner && live_count == before && map->count == 5);
    meo_release_owner();
    meo_weak_release(expired_key);

    for (size_t i = 0; i < 5; ++i)
        meo_release_owner();
    CHECK(!map->count && cascade_releases == released_before + 7);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_weak_embedded_churn(void) {
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_cascade_value};
    MeoOwner map_owner, target_owner, child_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    size_t empty_bytes = 0;
    unsigned released_before = cascade_releases;
    for (unsigned i = 0; i < 4096; ++i) {
        MeoObject *target = meo_new_owner(&target_owner, &target_type);
        meo_map_entry_1 staged = {0};
        staged.key = meo_weak_from_owner(target);
        MeoWeakControl *weak = staged.key;
        meo_new_owner(&child_owner, &value_type);
        CHECK(meo_map_put_weak_embedded(map, &staged.header, offsetof(meo_map_entry_1, weak_entry),
                                      &weak, &child_owner, 0) == MEO_EMBED_OK);
        CHECK(!weak && map->count == 1);
        unsigned allocations_before = attempts;
        meo_release_owner();
        CHECK(attempts == allocations_before && !map->count && map->capacity == 8);
        CHECK(live_count == 2 && cascade_releases == released_before + i + 1);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

typedef struct {
    MeoWeakControl *weak;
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

static void weak_embedded_check_model(MeoValueMap *map, WeakEmbeddedModelNode *nodes) {
    size_t entries = 0;
    for (int i = 0; i < 64; ++i) {
        if (!nodes[i].weak) continue;
        MeoObject *object = meo_weak_target(nodes[i].weak);
        CHECK((object != NULL) == nodes[i].alive);
        if (nodes[i].alive) {
            MeoMapEntry *entry = meo_map_at(map, &nodes[i].weak);
            if (nodes[i].child < 0) {
                CHECK(!entry);
            } else {
                CHECK(entry && nodes[nodes[i].child].alive);
                CHECK(entry->owned == meo_weak_target(nodes[nodes[i].child].weak));
                ++entries;
            }
        } else {
            meo_weak_release(nodes[i].weak);
            nodes[i].weak = NULL;
        }
    }
    CHECK(map->count == entries);
    CHECK(map->capacity <= 128);
    #ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
    #endif
}

static void probe_weak_embedded_randomized(void) {
    static const MeoTypeInfo root_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_cascade_value};
    static const unsigned seeds[] = {1, 17, 103, 20261210, 2147483646};
    MeoOwner map_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    size_t empty_bytes = live_bytes;
    unsigned operations[5] = {0};
    unsigned long_cascades = 0;

    for (size_t seed_index = 0; seed_index < sizeof(seeds) / sizeof(seeds[0]); ++seed_index) {
        unsigned random = seeds[seed_index];
        for (unsigned round = 0; round < 12; ++round) {
            WeakEmbeddedModelNode nodes[64] = {0};
            MeoOwner weak_owners[64];
            for (int i = 0; i < 64; ++i)
                meo_track_weak(&weak_owners[i], &nodes[i].weak);
            MeoOwner root_owner;
            MeoObject *root = meo_new_owner(&root_owner, &root_type);
            for (int i = 0; i < 4; ++i) {
                MeoObject *key = meo_allocate_object(&root_type);
                CHECK(key);
                meo_link_child(root, key);
                nodes[i].weak = meo_weak_from_owner(key);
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
                    MeoObject *key = meo_weak_target(nodes[selected].weak);
                    meo_map_entry_1 staged = {0};
                    staged.key = meo_weak_from_owner(key);
                    MeoWeakControl *weak = staged.key;
                    MeoOwner child_owner;
                    MeoObject *child = meo_new_owner(&child_owner, &value_type);
                    MeoWeakControl *child_weak = meo_weak_from_owner(child);
                    if (replacing)
                        expected_releases = weak_embedded_expire_model(nodes, nodes[selected].child);
                    CHECK(meo_map_put_weak_embedded(map, &staged.header, offsetof(meo_map_entry_1, weak_entry),
                                                  &weak, &child_owner, replacing) == MEO_EMBED_OK);
                    CHECK(!weak);
                    nodes[available].weak = child_weak;
                    nodes[available].alive = 1;
                    nodes[available].child = -1;
                    nodes[selected].child = available;
                    ++operations[replacing ? 1 : 0];
                } else if (choice < 90 && choice >= 75 && selected >= 0) {
                    expected_releases = weak_embedded_expire_model(nodes, nodes[selected].child);
                    nodes[selected].child = -1;
                    CHECK(meo_map_remove(map, &nodes[selected].weak));
                    ++operations[2];
                } else if (choice < 95 && choice >= 90 && selected >= 0) {
                    MeoObject *key = meo_weak_target(nodes[selected].weak);
                    expected_releases = weak_embedded_expire_model(nodes, selected);
                    meo_destroy_subtree(key);
                    ++operations[3];
                } else if (choice >= 95) {
                    for (int i = 0; i < 4; ++i) {
                        if (nodes[i].alive && nodes[i].child >= 0) {
                            expected_releases += weak_embedded_expire_model(nodes, nodes[i].child);
                            nodes[i].child = -1;
                        }
                    }
                    meo_map_clear(map);
                    ++operations[4];
                }
                if (expected_releases >= 2) ++long_cascades;
                CHECK(cascade_releases == before + expected_releases);
                weak_embedded_check_model(map, nodes);
            }
            unsigned before = cascade_releases, expected_releases = 0;
            for (int i = 0; i < 4; ++i)
                if (nodes[i].alive) expected_releases += weak_embedded_expire_model(nodes, i);
            meo_release_owner();
            CHECK(cascade_releases == before + expected_releases);
            weak_embedded_check_model(map, nodes);
            for (int i = 0; i < 64; ++i) meo_release_owner();
            meo_map_clear(map);
            CHECK(live_count == 1 && live_bytes == empty_bytes);
        }
    }
    for (int i = 0; i < 5; ++i) CHECK(operations[i] > 0);
    CHECK(long_cascades > 0);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static int probe_weak_key_map(void) {
    probe_reentrant_expiration();
    probe_cascade_traversal();
    probe_weak_embedded_commit();
    probe_weak_embedded_churn();
    probe_weak_embedded_randomized();
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    const size_t offset = offsetof(meo_map_entry_1, weak_entry);
    MeoOwner map_owner, target_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned i = 0; i < 4096; ++i) {
        MeoObject *target = meo_new_owner(&target_owner, &target_type);
        meo_map_entry_1 staged = weak_key_stage(target, "dynamic value");
        MeoWeakControl *weak = staged.key;
        CHECK(meo_map_put_weak_key(map, &staged.header, 0, offset, &weak) == MEO_EMBED_OK && !weak);
        CHECK(map->count == 1 && map->capacity == 8 && target->weak_block->weak_count == 1);
        meo_release_owner();
        CHECK(map->count == 0 && map->capacity == 8 && live_count == 2);
        if (!empty_bytes) empty_bytes = live_bytes;
        CHECK(live_bytes == empty_bytes);
    }

    MeoOwner owners[5];
    MeoObject *targets[5];
    for (size_t i = 0; i < 4; ++i) {
        targets[i] = meo_new_owner(&owners[i], &target_type);
        meo_map_entry_1 staged = weak_key_stage(targets[i], "original");
        MeoWeakControl *weak = staged.key;
        CHECK(meo_map_put_weak_key(map, &staged.header, 0, offset, &weak) == MEO_EMBED_OK && !weak);
    }
    CHECK(map->count == 4 && map->capacity == 8);
    meo_map_entry_1 update = weak_key_stage(targets[0], "replacement");
    MeoWeakControl *update_weak = update.key;
    size_t before = live_count, before_bytes = live_bytes;
    fail_at = attempts + 1;
    CHECK(meo_map_put_weak_key(map, &update.header, 0, offset, &update_weak) == MEO_EMBED_NO_MEMORY);
    fail_at = 0;
    CHECK(update_weak && live_count == before && live_bytes == before_bytes);
    CHECK(meo_string_equal(((meo_map_entry_1 *)meo_map_at(map, &update_weak))->value, meo_string_literal("original")));
    CHECK(meo_map_put_weak_key(map, &update.header, 0, offset, &update_weak) == MEO_EMBED_OK && !update_weak);
    MeoWeakControl *key = targets[0]->weak_block;
    CHECK(meo_string_equal(((meo_map_entry_1 *)meo_map_at(map, &key))->value, meo_string_literal("replacement")));
    CHECK(targets[0]->weak_block->weak_count == 1 && map->count == 4);

    targets[4] = meo_new_owner(&owners[4], &target_type);
    meo_map_entry_1 fifth = weak_key_stage(targets[4], "fifth");
    MeoWeakControl *fifth_weak = fifth.key;
    before = live_count;
    before_bytes = live_bytes;
    MeoMapEntry **table = map->table;
    for (unsigned failure = 1; failure <= 3; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_map_put_weak_key(map, &fifth.header, 0, offset, &fifth_weak) == MEO_EMBED_NO_MEMORY);
        fail_at = 0;
        CHECK(fifth_weak && map->table == table && map->count == 4 && map->capacity == 8);
        CHECK(live_count == before && live_bytes == before_bytes && !meo_map_at(map, &fifth_weak));
    }
    CHECK(meo_map_put_weak_key(map, &fifth.header, 0, offset, &fifth_weak) == MEO_EMBED_OK && !fifth_weak);
    CHECK(map->count == 5 && map->capacity == 16);
    for (size_t i = 0; i < 5; ++i)
        meo_release_owner();
    CHECK(map->count == 0 && live_count == 2);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    return 0;
}
