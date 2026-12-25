#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "embedded runtime check failed at line %d: %s\n", __LINE__, #condition); \
        ExitProcess(95); \
    } \
} while (0)

typedef struct TestNode {
    MeoObject header;
    MeoObject *child;
    MeoWeakControl *observer;
    int64_t value;
} TestNode;

static MeoWeakControl *invalid_before_release[2];

static void release_test_node(MeoObject *object) {
    TestNode *node = (TestNode *)object;
    for (size_t i = 0; i < 2; ++i)
        CHECK(!meo_weak_target(invalid_before_release[i]));
    meo_weak_release(node->observer);
}

static const MeoTypeInfo node_type = {sizeof(TestNode), release_test_node};

static void probe_weak_list_cleanup(void) {
    MeoOwner list_owner, other_owner, target_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoEmbeddedList *other = meo_list_new_stored(&other_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoObject *target = meo_new_owner(&target_owner, &node_type);
    MeoWeakControl *weak = NULL;
    CHECK(meo_list_add_weak(list, &weak) == MEO_EMBED_INVALID_WEAK);
    for (size_t i = 0; i < 6; ++i) {
        weak = meo_weak_from_owner(target);
        CHECK(meo_list_add_weak(list, &weak) == MEO_EMBED_OK && !weak);
    }
    CHECK(meo_list_remove(list, 1) == MEO_EMBED_OK);
    CHECK(meo_list_remove_expired(list) == 0);
    weak = meo_weak_from_owner(target);
    CHECK(meo_list_add_weak(other, &weak) == MEO_EMBED_OK && !weak);
    weak = meo_weak_from_owner(target);
    size_t before_failure = live_count;
    fail_at = attempts + 1;
    CHECK(meo_list_set_weak(list, 0, &weak) == MEO_EMBED_NO_MEMORY);
    CHECK(weak && live_count == before_failure && meo_list_read_weak(list, 0) == weak);
    fail_at = 0;
    meo_weak_release(weak);
    weak = NULL;
    CHECK(meo_list_set_weak(list, 0, &weak) == MEO_EMBED_OK);

    const uint64_t version = list->version, other_version = other->version;
    CHECK(live_count == 11);
    meo_release_owner();
    /* The two lists and their buffers are the only allocations left. */
    CHECK(live_count == 4 && list->count == 0 && other->count == 0);
    CHECK(list->version == version && other->version == other_version);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_clear_storage(void) {
    MeoOwner list_owner, target_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoMaybeString), meo_list_drop_maybe_text);
    MeoMaybeString text = {.present = 1};
    meo_string_append(&text.value, meo_string_literal("allocated value"));
    CHECK(meo_list_add_stored(list, &text) == MEO_EMBED_OK);
    CHECK(live_count == 3);
    CHECK(meo_list_clear(list) == MEO_EMBED_OK && live_count == 1);
    CHECK(!list->count && !list->capacity && !list->storage);
    CHECK(meo_list_clear(list) == MEO_EMBED_OK && live_count == 1);
    meo_release_owner();

    MeoObject *target = meo_new_owner(&target_owner, &node_type);
    list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoWeakControl *weak = meo_weak_from_owner(target);
    CHECK(meo_list_add_weak(list, &weak) == MEO_EMBED_OK && !weak);
    CHECK(live_count == 5);
    CHECK(meo_list_clear(list) == MEO_EMBED_OK && live_count == 2);
    CHECK(!target->weak_block && !list->capacity && !list->storage);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_weak_insertion_rollback(void) {
    MeoOwner list_owner, target_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoObject *target = meo_new_owner(&target_owner, &node_type);
    MeoWeakControl *staged = meo_weak_from_owner(target);
    MeoWeakControl *first = meo_weak_copy(staged);
    CHECK(meo_list_add_weak(list, &first) == MEO_EMBED_OK && !first);
    while (list->count < list->capacity) {
        MeoWeakControl *entry = meo_weak_copy(staged);
        CHECK(meo_list_add_weak(list, &entry) == MEO_EMBED_OK && !entry);
    }

    const size_t before = live_count, count = list->count, capacity = list->capacity;
    const uint64_t version = list->version;
    unsigned char *storage = list->storage;
    for (unsigned stage = 1; stage <= 2; ++stage) {
        fail_at = attempts + stage;
        CHECK(meo_list_insert_weak(list, 0, &staged) == MEO_EMBED_NO_MEMORY);
        CHECK(staged && live_count == before && staged->weak_count == count + 1);
        CHECK(list->count == count && list->capacity == capacity);
        CHECK(list->version == version && list->storage == storage);
        CHECK(meo_list_read_weak(list, 0) == staged && meo_list_read_weak(list, 1) == staged);
    }
    fail_at = 0;
    CHECK(meo_list_insert_weak(list, 0, &staged) == MEO_EMBED_OK && !staged);
    CHECK(meo_list_read_weak(list, 0) == target->weak_block);
    CHECK(meo_list_read_weak(list, 1) == target->weak_block);
    meo_release_owner();
    CHECK(live_count == 2 && list->count == 0);
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_replacement_cleanup(void) {
    MeoOwner list_owner, first_owner, second_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoString), meo_list_drop_text);
    MeoString original = {0}, replacement = {0};
    meo_string_append(&original, meo_string_literal("old value"));
    CHECK(meo_list_add_stored(list, &original) == MEO_EMBED_OK);
    meo_string_append(&replacement, meo_string_literal("new value"));
    CHECK(live_count == 4);
    meo_list_set_stored(list, 0, &replacement);
    CHECK(live_count == 3 && list->count == 1);
    CHECK(meo_list_remove(list, 0) == MEO_EMBED_OK && live_count == 2);
    meo_release_owner();

    MeoObject *first = meo_new_owner(&first_owner, &node_type);
    MeoObject *second = meo_new_owner(&second_owner, &node_type);
    list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoWeakControl *weak = meo_weak_from_owner(first);
    CHECK(meo_list_add_weak(list, &weak) == MEO_EMBED_OK && !weak);
    weak = meo_weak_from_owner(second);
    const size_t before = live_count;
    fail_at = attempts + 1;
    CHECK(meo_list_set_weak(list, 0, &weak) == MEO_EMBED_NO_MEMORY);
    CHECK(live_count == before && weak == second->weak_block);
    CHECK(meo_list_read_weak(list, 0) == first->weak_block && first->weak_block);
    fail_at = 0;
    CHECK(meo_list_set_weak(list, 0, &weak) == MEO_EMBED_OK && !weak);
    CHECK(!first->weak_block && meo_list_read_weak(list, 0) == second->weak_block);
    CHECK(meo_list_remove(list, 0) == MEO_EMBED_OK && !second->weak_block && live_count == 4);
    meo_release_owner();
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_reserve_buffer(MeoEmbeddedList *list) {
    const size_t count = list->count, capacity = list->capacity, before = live_count;
    const uint64_t version = list->version;
    const void *storage = list->element_size ? (const void *)list->storage : (const void *)list->items;
    fail_at = attempts + 1;
    CHECK(meo_list_reserve(list, (int64_t)capacity + 8) == MEO_EMBED_NO_MEMORY);
    CHECK(list->count == count && list->capacity == capacity && list->version == version);
    CHECK((list->element_size ? (const void *)list->storage : (const void *)list->items) == storage);
    CHECK(live_count == before);
    fail_at = 0;

    CHECK(meo_list_reserve(list, (int64_t)capacity + 8) == MEO_EMBED_OK);
    CHECK(list->count == count && list->capacity == capacity + 8 && list->version == version);
    CHECK(live_count == before && !list->active_iterators);
    unsigned used = attempts;
    CHECK(meo_list_reserve(list, (int64_t)capacity) == MEO_EMBED_OK);
    CHECK(attempts == used && list->capacity == capacity + 8);
}

static void probe_list_reserve(void) {
    MeoOwner list_owner, target_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoString), meo_list_drop_text);
    MeoString text = {0};
    meo_string_append(&text, meo_string_literal("allocated"));
    CHECK(meo_list_add_stored(list, &text) == MEO_EMBED_OK);
    probe_reserve_buffer(list);
    CHECK(meo_string_equal(*(MeoString *)meo_list_stored_at(list, 0), text));
    meo_release_owner();
    CHECK(live_count == 0);

    list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoObject *target = meo_new_owner(&target_owner, &node_type);
    MeoWeakControl *weak = meo_weak_from_owner(target);
    CHECK(meo_list_add_weak(list, &weak) == MEO_EMBED_OK && !weak);
    probe_reserve_buffer(list);
    CHECK(meo_weak_target(meo_list_read_weak(list, 0)) == target);
    unsigned search_attempts = attempts;
    CHECK(meo_list_identity_index(list, target, 0) == 0);
    CHECK(meo_list_identity_index(list, target, 1) == 0);
    CHECK(meo_list_identity_index(list, NULL, 1) == -1);
    CHECK(attempts == search_attempts && target->weak_block->weak_count == 1);
    meo_release_owner();
    CHECK(list->count == 0 && live_count == 2);
    CHECK(meo_list_identity_index(list, NULL, 1) == -1);
    meo_release_owner();

    list = meo_list_new_owner(&list_owner, &node_type);
    CHECK(meo_list_append(list, &weak) == MEO_EMBED_OK);
    probe_reserve_buffer(list);
    CHECK(meo_weak_target(weak) == list->items[0]);
    search_attempts = attempts;
    CHECK(meo_list_identity_index(list, meo_weak_target(weak), 1) == 0);
    CHECK(meo_list_identity_index(list, NULL, 1) == -1);
    CHECK(attempts == search_attempts && weak->weak_count == 1);
    meo_release_owner();
    CHECK(!meo_weak_target(weak));
    meo_weak_release(weak);
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_bulk_removal(void) {
    MeoOwner list_owner, first_owner, second_owner;
    MeoEmbeddedList *list = meo_list_new_stored(&list_owner, sizeof(MeoString), meo_list_drop_text);
    const MeoString needle = meo_string_literal("drop");
    for (size_t i = 0; i < 5; ++i) {
        MeoString word = {0};
        meo_string_append(&word, i % 2 ? meo_string_literal("keep") : needle);
        CHECK(meo_list_add_stored(list, &word) == MEO_EMBED_OK);
    }
    size_t kept = 0, before = live_count;
    unsigned used = attempts;
    for (size_t i = 0; i < list->count; ++i) {
        MeoString item = *(MeoString *)meo_list_stored_at(list, i);
        kept = meo_list_compact_slot(list, i, kept, meo_string_equal(item, needle));
    }
    CHECK(meo_list_finish_compaction(list, kept) == 3 && live_count == before - 3);
    CHECK(attempts == used && list->count == 2);
    meo_release_owner();

    list = meo_list_new_stored(&list_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);
    MeoObject *first = meo_new_owner(&first_owner, &node_type);
    MeoObject *second = meo_new_owner(&second_owner, &node_type);
    for (size_t i = 0; i < 4; ++i) {
        MeoWeakControl *entry = meo_weak_from_owner(i % 2 ? second : first);
        CHECK(meo_list_add_weak(list, &entry) == MEO_EMBED_OK && !entry);
    }
    before = live_count;
    used = attempts;
    CHECK(meo_list_remove_all_identity(list, first) == 2 && live_count == before - 3);
    CHECK(attempts == used && !first->weak_block && list->count == 2);
    CHECK(meo_weak_target(meo_list_read_weak(list, 0)) == second);
    CHECK(meo_weak_target(meo_list_read_weak(list, 1)) == second);
    meo_release_owner();
    CHECK(list->count == 0);
    CHECK(live_count == 3);
    meo_release_owner();
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static void probe_list_model(void) {
    MeoOwner owner;
    MeoEmbeddedList *list = meo_list_new_stored(&owner, sizeof(int64_t), NULL);
    int64_t expected[64];
    size_t length = 0;
    uint32_t random = 0x78a36d21u;
    for (unsigned step = 0; step < 512; ++step) {
        random = random * 1664525u + 1013904223u;
        unsigned operation = (random >> 16) % 8;
        int64_t value = (random >> 8) % 7;
        size_t index = length ? (random >> 19) % length : 0;
        if (operation <= 1 && length < 64) {
            if (!operation)
                index = length;
            CHECK(meo_list_insert_stored(list, index, &value) == MEO_EMBED_OK);
            for (size_t j = length; j > index; --j)
                expected[j] = expected[j - 1];
            expected[index] = value;
            ++length;
        } else if (operation == 2 && length) {
            meo_list_set_stored(list, index, &value);
            expected[index] = value;
        } else if (operation == 3 && length) {
            CHECK(meo_list_remove(list, index) == MEO_EMBED_OK);
            for (size_t j = index + 1; j < length; ++j)
                expected[j - 1] = expected[j];
            --length;
        } else if (operation == 4) {
            size_t kept = 0, expected_kept = 0;
            for (size_t j = 0; j < length; ++j) {
                int64_t item = *(int64_t *)meo_list_stored_at(list, j);
                kept = meo_list_compact_slot(list, j, kept, item == value);
                if (expected[j] != value)
                    expected[expected_kept++] = expected[j];
            }
            CHECK(kept == expected_kept);
            CHECK(meo_list_finish_compaction(list, kept) == (int64_t)(length - expected_kept));
            length = expected_kept;
        } else if (operation == 5) {
            size_t minimum = list->capacity + 3;
            const uint64_t version = list->version;
            unsigned char *original = list->storage;
            fail_at = attempts + 1;
            CHECK(meo_list_reserve(list, (int64_t)minimum) == MEO_EMBED_NO_MEMORY);
            CHECK(list->storage == original && list->version == version && list->count == length);
            fail_at = 0;
            CHECK(meo_list_reserve(list, (int64_t)minimum) == MEO_EMBED_OK);
            CHECK(list->capacity == minimum && list->version == version);
        } else if (operation == 6 && (step % 11) == 0) {
            CHECK(meo_list_clear(list) == MEO_EMBED_OK);
            length = 0;
        } else if (operation == 7) {
            CHECK(meo_list_insert_stored(list, length + 1, &value) == MEO_EMBED_BOUNDS);
            CHECK(meo_list_remove(list, length) == MEO_EMBED_BOUNDS);
        }
        CHECK(list->count == length && list->count <= list->capacity);
        CHECK(live_count == 1 + (list->storage != NULL));
        for (size_t j = 0; j < length; ++j)
            CHECK(*(int64_t *)meo_list_stored_at(list, j) == expected[j]);
    }
    meo_release_owner();
    CHECK(live_count == 0 && !meo_owners);
}

static int probe_embedded_list(void) {
    MeoOwner owner;
    TestNode *root = meo_new_owner(&owner, &node_type);
    CHECK(meo_list_create_field(&root->header, &root->child, &node_type) == MEO_EMBED_OK);
    MeoEmbeddedList *list = (MeoEmbeddedList *)root->child;
    MeoWeakControl *first = NULL, *child = NULL, *replacement = NULL;
    MeoWeakControl *cleared = NULL, *sibling = NULL;
    CHECK(meo_list_append(list, &first) == MEO_EMBED_OK);
    TestNode *original = (TestNode *)meo_weak_target(first);
    original->value = 42;
    CHECK(meo_embedded_create(&original->header, &original->child, &node_type) == MEO_EMBED_OK);
    child = meo_weak_acquire(original->child);
    CHECK(child);
    TestNode *descendant = (TestNode *)meo_weak_target(child);
    descendant->observer = meo_weak_acquire(&original->header);
    original->observer = meo_weak_acquire(&descendant->header);
    CHECK(descendant->observer && original->observer);
    while (list->count < list->capacity)
        CHECK(meo_list_append(list, NULL) == MEO_EMBED_OK);

    const size_t count = list->count, capacity = list->capacity, live_before = live_count;
    const uint64_t version = list->version;
    MeoObject **storage = list->items;
    for (unsigned stage = 1; stage <= 3; ++stage) {
        MeoWeakControl *result = first;
        fail_at = attempts + stage;
        CHECK(meo_list_insert_embedded_prepared(list, 1, &result, NULL) == MEO_EMBED_NO_MEMORY);
        CHECK(result == first && list->count == count && list->capacity == capacity);
        CHECK(list->items == storage && list->version == version && live_count == live_before);
        CHECK(meo_weak_target(first) == &original->header && original->value == 42);
    }
    fail_at = 0;
    MeoObject *former_second = list->items[1];
    CHECK(meo_list_insert_embedded_prepared(list, 1, NULL, NULL) == MEO_EMBED_OK);
    CHECK(list->capacity > capacity && meo_weak_target(first) == &original->header);
    CHECK(list->items[0] == &original->header && original->value == 42);
    CHECK(list->items[2] == former_second);

    for (unsigned stage = 1; stage <= 2; ++stage) {
        size_t before = live_count;
        uint64_t before_version = list->version;
        fail_at = attempts + stage;
        CHECK(meo_list_replace(list, 0, &replacement) == MEO_EMBED_NO_MEMORY);
        CHECK(!replacement && list->items[0] == &original->header);
        CHECK(list->version == before_version && live_count == before);
    }
    fail_at = 0;
    invalid_before_release[0] = first;
    invalid_before_release[1] = child;
    CHECK(meo_list_replace(list, 0, &replacement) == MEO_EMBED_OK);
    CHECK(!meo_weak_target(first) && !meo_weak_target(child));
    invalid_before_release[0] = invalid_before_release[1] = NULL;
    CHECK(meo_list_remove(list, 0) == MEO_EMBED_OK && !meo_weak_target(replacement));
    CHECK(meo_list_remove(list, list->count) == MEO_EMBED_BOUNDS);
    CHECK(meo_list_observe(list, 0, &cleared) == MEO_EMBED_OK);
    CHECK(meo_list_observe(list, 1, &sibling) == MEO_EMBED_OK);
    invalid_before_release[0] = cleared;
    invalid_before_release[1] = sibling;
    CHECK(meo_list_clear(list) == MEO_EMBED_OK && list->count == 0);
    CHECK(!list->items && !list->capacity);
    invalid_before_release[0] = invalid_before_release[1] = NULL;
    CHECK(!meo_weak_target(cleared) && !meo_weak_target(sibling));
    CHECK(meo_list_append(list, NULL) == MEO_EMBED_OK);
    list->version = UINT64_MAX;
    CHECK(meo_list_clear(list) == MEO_EMBED_LIMIT && list->count == 1);
    CHECK(meo_list_append(list, NULL) == MEO_EMBED_LIMIT);
    meo_release_owner();
    CHECK(live_count == 5);
    meo_weak_release(first);
    meo_weak_release(child);
    meo_weak_release(replacement);
    meo_weak_release(cleared);
    meo_weak_release(sibling);

    root = meo_new_owner(&owner, &node_type);
    TestNode *tail = root;
    for (int i = 0; i < 1024; ++i) {
        CHECK(meo_embedded_create(&tail->header, &tail->child, &node_type) == MEO_EMBED_OK);
        tail = (TestNode *)tail->child;
    }
    child = meo_weak_acquire(&tail->header);
    CHECK(child);
    meo_release_owner();
    CHECK(!meo_weak_target(child) && live_count == 1);
    meo_weak_release(child);

    list = meo_list_new_owner(&owner, &node_type);
    CHECK(meo_list_append(list, &first) == MEO_EMBED_OK);
    meo_release_owner();
    CHECK(!meo_weak_target(first) && live_count == 1);
    meo_weak_release(first);
    CHECK(live_count == 0 && !meo_owners);
    probe_weak_list_cleanup();
    probe_clear_storage();
    probe_weak_insertion_rollback();
    probe_replacement_cleanup();
    probe_list_reserve();
    probe_bulk_removal();
    probe_list_model();
    return 0;
}

#undef CHECK
