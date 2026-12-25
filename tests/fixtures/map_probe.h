#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "map runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

typedef struct {
    MeoMapEntry header;
    MeoString key;
    MeoString value;
} ProbeMapEntry;

/* Force all keys into the same probe chain, including across the wraparound. */
static uint64_t colliding_hash(const void *key, uint64_t seed) {
    (void)key;
    (void)seed;
    return UINT64_MAX;
}

static int same_key(const MeoMapEntry *entry, const void *key) {
    return meo_string_equal(((const ProbeMapEntry *)entry)->key, *(const MeoString *)key);
}

static void drop_entry(MeoMapEntry *entry) {
    ProbeMapEntry *item = (ProbeMapEntry *)entry;
    meo_string_release(&item->key);
    meo_string_release(&item->value);
}

static ProbeMapEntry staged_entry(const char *key, const char *value) {
    ProbeMapEntry entry = {0};
    meo_string_append(&entry.key, meo_string_literal(key));
    meo_string_append(&entry.value, meo_string_literal(value));
    return entry;
}

static void put_entry(MeoValueMap *map, const char *key, const char *value) {
    ProbeMapEntry entry = staged_entry(key, value);
    CHECK(meo_map_put(map, &entry.key, &entry.header, 0) == MEO_EMBED_OK);
}

static ProbeMapEntry *find_entry(MeoValueMap *map, const char *key) {
    MeoString name = meo_string_literal(key);
    return (ProbeMapEntry *)meo_map_at(map, &name);
}

typedef struct {
    MeoMapEntry header;
    MeoString key;
    MeoWeakEntry *value;
} ProbeWeakMapEntry;

static int same_weak_key(const MeoMapEntry *entry, const void *key) {
    return meo_string_equal(((const ProbeWeakMapEntry *)entry)->key, *(const MeoString *)key);
}

static void drop_weak_map_entry(MeoMapEntry *entry) {
    ProbeWeakMapEntry *item = (ProbeWeakMapEntry *)entry;
    meo_string_release(&item->key);
    meo_weak_entry_drop(&item->value);
}

static void probe_weak_map_expiration(void) {
    const MeoMapType type = {sizeof(ProbeWeakMapEntry), colliding_hash, same_weak_key, drop_weak_map_entry};
    const MeoTypeInfo target_type = {sizeof(MeoObject)};
    const size_t offset = offsetof(ProbeWeakMapEntry, value);
    MeoOwner map_owner, list_owner, target_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &type);
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoObject *target = meo_new_owner(&target_owner, &target_type);
    MeoWeakControl *staged = meo_weak_from_owner(target);
    CHECK(meo_list_add_weak(list, &staged) == MEO_EMBED_OK && !staged);

    const char *keys[] = {"one", "two", "three", "four"};
    for (size_t i = 0; i < 4; ++i) {
        ProbeWeakMapEntry item = {0};
        meo_string_append(&item.key, meo_string_literal(keys[i]));
        staged = meo_weak_from_owner(target);
        CHECK(meo_map_put_weak(map, &item.key, &item.header, 1, offset, &staged) == MEO_EMBED_OK && !staged);
    }
    CHECK(map->count == 4 && map->capacity == 8 && target->weak_block->weak_count == 5);
    ProbeWeakMapEntry fifth = {0};
    meo_string_append(&fifth.key, meo_string_literal("five"));
    staged = meo_weak_from_owner(target);
    size_t before = live_count;
    for (unsigned failure = 1; failure <= 3; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_map_put_weak(map, &fifth.key, &fifth.header, 1, offset, &staged) == MEO_EMBED_NO_MEMORY);
        CHECK(staged && staged->weak_count == 6 && live_count == before);
        CHECK(map->count == 4 && map->capacity == 8 && !meo_map_at(map, &fifth.key));
    }
    fail_at = 0;
    CHECK(meo_map_put_weak(map, &fifth.key, &fifth.header, 1, offset, &staged) == MEO_EMBED_OK && !staged);
    CHECK(map->count == 5 && map->capacity == 16 && target->weak_block->weak_count == 6);
    before = live_count;
    meo_release_owner();
    /* Target, control block, registrations, map entries, and their keys are gone. */
    CHECK(live_count == before - 18 && map->count == 0 && list->count == 0);
    CHECK(meo_map_remove_expired(map, offset) == 0 && live_count == 4);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

typedef struct {
    MeoObject header;
    MeoObject *child;
    MeoString label;
} ProbeOwnedValue;

static void drop_owned_value(MeoObject *object) {
    meo_string_release(&((ProbeOwnedValue *)object)->label);
}

static ProbeOwnedValue *stage_owned_value(MeoOwner *owner) {
    static const MeoTypeInfo leaf_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(ProbeOwnedValue), drop_owned_value};
    ProbeOwnedValue *value = meo_new_owner(owner, &value_type);
    meo_string_append(&value->label, meo_string_literal("owned buffer"));
    CHECK(meo_embedded_create(&value->header, &value->child, &leaf_type) == MEO_EMBED_OK);
    return value;
}

static void probe_embedded_map_rollback(void) {
    const MeoMapType type = {sizeof(ProbeMapEntry), colliding_hash, same_key, drop_entry};
    MeoOwner map_owner, staged_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &type);
    const char *keys[] = {"one", "two", "three", "four"};
    for (size_t i = 0; i < 4; ++i) {
        ProbeMapEntry entry = {0};
        entry.key = meo_string_literal(keys[i]);
        ProbeOwnedValue *child = stage_owned_value(&staged_owner);
        CHECK(meo_map_put_embedded(map, &entry.key, &entry.header, &staged_owner, 0) == MEO_EMBED_OK);
    }
    MeoObject *original = find_entry(map, "one")->header.owned;
    MeoWeakControl *old = meo_weak_from_owner(original);
    MeoWeakControl *old_child = meo_weak_from_owner(((ProbeOwnedValue *)original)->child);
    ProbeMapEntry fifth = {0};
    fifth.key = meo_string_literal("five");
    ProbeOwnedValue *child = stage_owned_value(&staged_owner);
    MeoMapEntry **storage = map->table;
    size_t before = live_count;
    for (unsigned failure = 1; failure <= 2; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_map_put_embedded(map, &fifth.key, &fifth.header, &staged_owner, 0) == MEO_EMBED_NO_MEMORY);
        CHECK(map->table == storage && map->count == 4 && map->capacity == 8);
        CHECK(meo_owners == &staged_owner && live_count == before && !find_entry(map, "five"));
        CHECK(find_entry(map, "one")->header.owned == original && meo_weak_target(old) == original);
    }
    fail_at = 0;
    CHECK(meo_map_put_embedded(map, &fifth.key, &fifth.header, &staged_owner, 0) == MEO_EMBED_OK);
    CHECK(map->capacity == 16 && meo_weak_target(old) == original);

    ProbeMapEntry replacement = {0};
    replacement.key = meo_string_literal("one");
    child = stage_owned_value(&staged_owner);
    before = live_count;
    CHECK(meo_map_put_embedded(map, &replacement.key, &replacement.header, &staged_owner, 1) == MEO_EMBED_OK);
    CHECK(live_count == before - 3 && !meo_weak_target(old) && !meo_weak_target(old_child));
    CHECK(meo_map_ordered(map)[0]->owned == &child->header && map->count == 5);
    meo_weak_release(old);
    meo_weak_release(old_child);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

enum { MODEL_KEY_COUNT = 24, MODEL_STEPS = 768 };

typedef struct {
    int present;
    int value;
} ModelMapValue;

static void check_map_model(MeoValueMap *map, const ModelMapValue *model,
                            const size_t *order, size_t count) {
    CHECK(map->count == count);
    for (size_t key = 0; key < MODEL_KEY_COUNT; ++key) {
        char name[16], value[16];
        snprintf(name, sizeof(name), "key%u", (unsigned)key);
        ProbeMapEntry *entry = find_entry(map, name);
        CHECK((entry != NULL) == model[key].present);
        if (entry) {
            snprintf(value, sizeof(value), "%d", model[key].value);
            CHECK(meo_string_equal(entry->value, meo_string_literal(value)));
        }
    }
    for (size_t i = 0; i < count; ++i) {
        char name[16];
        snprintf(name, sizeof(name), "key%u", (unsigned)order[i]);
        ProbeMapEntry *entry = (ProbeMapEntry *)meo_map_ordered(map)[i];
        CHECK(entry->header.order == i);
        CHECK(meo_string_equal(entry->key, meo_string_literal(name)));
    }
}

static void probe_colliding_map_model(void) {
    const MeoMapType type = {sizeof(ProbeMapEntry), colliding_hash, same_key, drop_entry};
    MeoOwner owner;
    MeoValueMap *map = meo_map_new_owner(&owner, &type);
    ModelMapValue model[MODEL_KEY_COUNT] = {{0}};
    size_t order[MODEL_KEY_COUNT], count = 0;
    uint32_t random = 0x4ea7213bu;
    unsigned failed_grows = 0, failed_entries = 0;

    for (unsigned step = 0; step < MODEL_STEPS; ++step) {
        random = random * 1664525u + 1013904223u;
        size_t key = (random >> 16) % MODEL_KEY_COUNT;
        unsigned operation = (random >> 25) % 5;
        int value = (int)(random & 0xffffu);
        char name[16], text[16];
        snprintf(name, sizeof(name), "key%u", (unsigned)key);
        snprintf(text, sizeof(text), "%d", value);

        if (step % 113 == 112) {
            meo_map_clear(map);
            memset(model, 0, sizeof(model));
            count = 0;
        } else if (operation <= 2) {
            ProbeMapEntry staged = staged_entry(name, text);
            int insert_only = operation == 2;
            if (!model[key].present) {
                size_t before = live_count, capacity = map->capacity, used = map->used;
                MeoMapEntry **table = map->table;
                fail_at = attempts + 1;
                CHECK(meo_map_put(map, &staged.key, &staged.header, insert_only) == MEO_EMBED_NO_MEMORY);
                CHECK(map->table == table && map->capacity == capacity && map->used == used);
                CHECK(live_count == before);
                check_map_model(map, model, order, count);
                ++failed_entries;
                if (!capacity || used >= capacity / 2) {
                    fail_at = attempts + 2;
                    CHECK(meo_map_put(map, &staged.key, &staged.header, insert_only) == MEO_EMBED_NO_MEMORY);
                    CHECK(map->table == table && map->capacity == capacity && map->used == used);
                    CHECK(live_count == before);
                    check_map_model(map, model, order, count);
                    ++failed_grows;
                }
                fail_at = 0;
            }
            MeoEmbedStatus status = meo_map_put(map, &staged.key, &staged.header, insert_only);
            if (insert_only && model[key].present) {
                CHECK(status == MEO_EMBED_BOUNDS);
                drop_entry(&staged.header);
            } else {
                CHECK(status == MEO_EMBED_OK);
                if (!model[key].present)
                    order[count++] = key;
                model[key] = (ModelMapValue){1, value};
            }
        } else if (operation == 3) {
            MeoString needle = meo_string_literal(name);
            CHECK(meo_map_remove(map, &needle) == model[key].present);
            if (model[key].present) {
                size_t i = 0;
                while (order[i] != key)
                    ++i;
                --count;
                memmove(order + i, order + i + 1, (count - i) * sizeof(*order));
                model[key].present = 0;
            }
        } else {
            CHECK((find_entry(map, name) != NULL) == model[key].present);
        }
        check_map_model(map, model, order, count);
        CHECK(live_count == 1 + (map->table != NULL) + count * 3);
    }
    CHECK(failed_entries > 100 && failed_grows > 10);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    printf("PASS %u forced-collision map operations, %u entry allocation failures, and %u growth failures\n",
           MODEL_STEPS, failed_entries, failed_grows);
}

typedef struct {
    MeoMapEntry header;
    int64_t key;
} ProbeSetEntry;

static int same_set_key(const MeoMapEntry *entry, const void *key) {
    return ((const ProbeSetEntry *)entry)->key == *(const int64_t *)key;
}

static void drop_set_key(MeoMapEntry *entry) {
    (void)entry;
}

static MeoEmbedStatus copy_set_key(MeoValueMap *set, const MeoMapEntry *source) {
    ProbeSetEntry staged = {.key = ((const ProbeSetEntry *)source)->key};
    uint8_t added;
    return meo_set_add(set, &staged.key, &staged.header, &added);
}

static void check_set_order(const MeoValueMap *set, const int64_t *expected, size_t count) {
    CHECK(set->count == count);
    for (size_t i = 0; i < count; ++i) {
        const ProbeSetEntry *entry = (const ProbeSetEntry *)meo_map_ordered(set)[i];
        CHECK(entry->key == expected[i] && entry->header.order == i);
        CHECK(meo_map_at(set, &expected[i]) == &entry->header);
    }
}

static void probe_set_rollback(void) {
    const MeoMapType type = {sizeof(ProbeSetEntry), colliding_hash, same_set_key, drop_set_key,
                            offsetof(ProbeSetEntry, key), copy_set_key, NULL, 1};
    const int64_t left_order[] = {3, 1, 5, 7};
    const int64_t right_order[] = {5, 2};
    const int64_t combined_order[] = {3, 1, 5, 7, 2};
    MeoOwner left_owner, right_owner;
    MeoValueMap *left = meo_map_new_owner(&left_owner, &type);
    MeoValueMap *right = meo_map_new_owner(&right_owner, &type);
    uint8_t added;
    for (size_t i = 0; i < 4; ++i) {
        ProbeSetEntry entry = {.key = left_order[i]};
        CHECK(meo_set_add(left, &entry.key, &entry.header, &added) == MEO_EMBED_OK && added);
    }
    for (size_t i = 0; i < 2; ++i) {
        ProbeSetEntry entry = {.key = right_order[i]};
        CHECK(meo_set_add(right, &entry.key, &entry.header, &added) == MEO_EMBED_OK && added);
    }
    ProbeSetEntry duplicate = {.key = 3};
    unsigned allocation_count = attempts;
    CHECK(meo_set_add(left, &duplicate.key, &duplicate.header, &added) == MEO_EMBED_OK && !added);
    CHECK(attempts == allocation_count);

    size_t before = live_count;
    MeoMapEntry **left_table = left->table, **right_table = right->table;
    ProbeSetEntry next = {.key = 2};
    for (unsigned failure = 1; failure <= 2; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_set_add(left, &next.key, &next.header, &added) == MEO_EMBED_NO_MEMORY);
        CHECK(!added && left->table == left_table && live_count == before);
        check_set_order(left, left_order, 4);
    }
    for (unsigned failure = 2; failure <= 8; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_set_combine(left, right, right, MEO_SET_UNION) == MEO_EMBED_NO_MEMORY);
        CHECK(left->table == left_table && right->table == right_table && live_count == before);
        check_set_order(left, left_order, 4);
        check_set_order(right, right_order, 2);
    }
    fail_at = 0;
    CHECK(meo_set_combine(left, right, right, MEO_SET_UNION) == MEO_EMBED_OK);
    check_set_order(left, left_order, 4);
    check_set_order(right, combined_order, 5);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static const MeoMapType stress_set_type = {
    sizeof(ProbeSetEntry), colliding_hash, same_set_key, drop_set_key,
    offsetof(ProbeSetEntry, key), copy_set_key, NULL, 1
};

static void populate_set(MeoValueMap *set, const int64_t *values, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        uint8_t added;
        ProbeSetEntry entry = {.key = values[i]};
        CHECK(meo_set_add(set, &entry.key, &entry.header, &added) == MEO_EMBED_OK && added);
    }
}

static void probe_set_churn(void) {
    enum { KEY_COUNT = 31, STEPS = 1024 };
    MeoOwner owner;
    MeoValueMap *set = meo_map_new_owner(&owner, &stress_set_type);
    int64_t order[KEY_COUNT];
    uint8_t present[KEY_COUNT] = {0};
    size_t count = 0, duplicates = 0, reinsertions = 0;
    uint8_t seen[KEY_COUNT] = {0};
    uint32_t random = 0x813fd4e1u;
    for (unsigned step = 0; step < STEPS; ++step) {
        random = random * 1664525u + 1013904223u;
        int64_t key = (random >> 16) % KEY_COUNT;
        if (step % 131 == 130) {
            meo_map_clear(set);
            memset(present, 0, sizeof(present));
            count = 0;
        } else if ((random >> 9) % 3 != 0) {
            ProbeSetEntry entry = {.key = key};
            uint8_t added;
            unsigned allocations_before = attempts;
            CHECK(meo_set_add(set, &entry.key, &entry.header, &added) == MEO_EMBED_OK);
            CHECK(added == !present[key]);
            if (added) {
                order[count++] = key;
                present[key] = 1;
                if (seen[key])
                    ++reinsertions;
                seen[key] = 1;
            } else {
                CHECK(attempts == allocations_before);
                ++duplicates;
            }
        } else {
            CHECK(meo_map_remove(set, &key) == present[key]);
            if (present[key]) {
                size_t index = 0;
                while (order[index] != key)
                    ++index;
                --count;
                memmove(order + index, order + index + 1, (count - index) * sizeof(*order));
                present[key] = 0;
            }
        }
        check_set_order(set, order, count);
        for (int64_t candidate = 0; candidate < KEY_COUNT; ++candidate)
            CHECK((meo_map_at(set, &candidate) != NULL) == present[candidate]);
        CHECK(live_count == 1 + (set->table != NULL) + count);
    }
    CHECK(duplicates > 100 && reinsertions > 100);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static unsigned probe_set_alias_failure(MeoSetOperation operation, int alias_left,
                                         const int64_t *expected, size_t expected_count) {
    const int64_t left_values[] = {9, 1, 7, 3, 11, 5, 13, 15, 17, 19, 21};
    const int64_t right_values[] = {1, 3, 5, 9, 13, 19, 2, 4};
    const size_t left_count = sizeof(left_values) / sizeof(*left_values);
    const size_t right_count = sizeof(right_values) / sizeof(*right_values);
    MeoOwner left_owner, right_owner;
    MeoValueMap *left = meo_map_new_owner(&left_owner, &stress_set_type);
    MeoValueMap *right = meo_map_new_owner(&right_owner, &stress_set_type);
    MeoValueMap *destination = alias_left ? left : right;
    populate_set(left, left_values, left_count);
    populate_set(right, right_values, right_count);
    size_t before = live_count;
    MeoMapEntry **left_table = left->table, **right_table = right->table;

    /* The temporary owner is the first allocation. The MEO tests inject failure there. */
    unsigned allocations = 2 + (unsigned)expected_count;
    for (size_t boundary = 4; boundary < expected_count; boundary *= 2)
        ++allocations;
    for (unsigned failure = 2; failure <= allocations; ++failure) {
        fail_at = attempts + failure;
        CHECK(meo_set_combine(left, right, destination, operation) == MEO_EMBED_NO_MEMORY);
        CHECK(left->table == left_table && right->table == right_table && live_count == before);
        check_set_order(left, left_values, left_count);
        check_set_order(right, right_values, right_count);
    }
    fail_at = 0;
    CHECK(meo_set_combine(left, right, destination, operation) == MEO_EMBED_OK);
    check_set_order(destination, expected, expected_count);
    if (alias_left)
        check_set_order(right, right_values, right_count);
    else
        check_set_order(left, left_values, left_count);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    return allocations - 1;
}

static void probe_set_stress(void) {
    const int64_t union_order[] = {9, 1, 7, 3, 11, 5, 13, 15, 17, 19, 21, 2, 4};
    const int64_t intersection_order[] = {9, 1, 3, 5, 13, 19};
    const int64_t difference_order[] = {7, 11, 15, 17, 21};
    unsigned failures = 0;
    probe_set_churn();
    for (int alias_left = 0; alias_left <= 1; ++alias_left) {
        failures += probe_set_alias_failure(MEO_SET_UNION, alias_left, union_order, 13);
        failures += probe_set_alias_failure(MEO_SET_INTERSECTION, alias_left, intersection_order, 6);
        failures += probe_set_alias_failure(MEO_SET_DIFFERENCE, alias_left, difference_order, 5);
    }
    printf("PASS 1024 forced-collision set operations and %u aliased set-operation allocation failures\n", failures);
}

static int probe_value_map(void) {
    const MeoMapType type = {sizeof(ProbeMapEntry), colliding_hash, same_key, drop_entry};
    MeoOwner owner;
    MeoValueMap *map = meo_map_new_owner(&owner, &type);
    const char *keys[] = {"alpha", "beta", "gamma", "delta"};
    for (size_t i = 0; i < 4; ++i)
        put_entry(map, keys[i], keys[i]);
    CHECK(map->count == 4 && map->capacity == 8);

    ProbeMapEntry candidate = staged_entry("epsilon", "fifth");
    MeoMapEntry **original = map->table;
    size_t before = live_count;
    for (unsigned step = 1; step <= 2; ++step) {
        fail_at = attempts + step;
        CHECK(meo_map_put(map, &candidate.key, &candidate.header, 1) == MEO_EMBED_NO_MEMORY);
        CHECK(map->table == original && map->count == 4 && map->used == 4 && map->capacity == 8);
        CHECK(live_count == before && !find_entry(map, "epsilon"));
        for (size_t i = 0; i < 4; ++i) {
            ProbeMapEntry *item = find_entry(map, keys[i]);
            CHECK(item && &item->header == meo_map_ordered(map)[i]);
            CHECK(meo_string_equal(item->value, meo_string_literal(keys[i])));
        }
    }
    fail_at = 0;
    CHECK(meo_map_put(map, &candidate.key, &candidate.header, 1) == MEO_EMBED_OK);
    CHECK(map->count == 5 && map->capacity == 16);

    MeoString alpha = meo_string_literal("alpha");
    before = live_count;
    CHECK(meo_map_remove(map, &alpha) && live_count == before - 3);
    CHECK(!find_entry(map, "alpha") && find_entry(map, "beta") && find_entry(map, "epsilon"));
    CHECK(meo_string_equal(((ProbeMapEntry *)meo_map_ordered(map)[0])->key, meo_string_literal("beta")));
    put_entry(map, "alpha", "at end");
    CHECK(meo_string_equal(((ProbeMapEntry *)meo_map_ordered(map)[4])->value, meo_string_literal("at end")));
    ProbeMapEntry *old_beta = find_entry(map, "beta");
    put_entry(map, "beta", "updated");
    CHECK(find_entry(map, "beta") == old_beta);
    CHECK(meo_string_equal(old_beta->value, meo_string_literal("updated")));
    CHECK(meo_map_ordered(map)[0] == &old_beta->header);

    for (unsigned i = 0; i < 64; ++i) {
        char name[16];
        snprintf(name, sizeof(name), "cycled%u", i);
        put_entry(map, name, "temporary");
        MeoString key = meo_string_literal(name);
        CHECK(meo_map_remove(map, &key));
    }
    CHECK(map->count == 5 && map->capacity == 16);
    meo_map_clear(map);
    CHECK(!map->count && !map->table && live_count == 1);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
    probe_weak_map_expiration();
    probe_embedded_map_rollback();
    probe_colliding_map_model();
    probe_set_rollback();
    probe_set_stress();
    return 0;
}

#undef CHECK
