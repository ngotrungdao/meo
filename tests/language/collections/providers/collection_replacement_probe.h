/* The program has one List<string> and one Map<string, string>, used in order. */
typedef MeoString ReplacementEntry;

static unsigned replacement_phase, replacement_start;
static size_t replacement_live;
static MeoObject *replacement_collection;
static uintptr_t old_buffers[2];

static int buffer_is_live(uintptr_t buffer) {
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if ((uintptr_t)live[i] == buffer)
            return 1;
    return 0;
}

static const ReplacementEntry *replacement_value(const ReplacementEntry **key) {
    if (replacement_phase < 2) {
        MeoEmbeddedList *list = (MeoEmbeddedList *)replacement_collection;
        *key = NULL;
        return list->count == 1 ? meo_list_stored_at(list, 0) : NULL;
    }
    MeoValueMap *map = (MeoValueMap *)replacement_collection;
    if (map->count != 1)
        return NULL;
    const meo_map_entry_1 *entry = (const meo_map_entry_1 *)meo_map_ordered(map)[0];
    *key = &entry->key;
    return &entry->value;
}

static int check_replacement_entry(const ReplacementEntry *entry, int64_t id,
                                   uintptr_t *buffers, int capture) {
    if (!entry) return 0;
    uintptr_t buffer = (uintptr_t)entry->bytes;
    char expected[48];
    snprintf(expected, sizeof(expected), "text:%lld:note:%lld", (long long)id, (long long)id);
    if (!buffer || !buffer_is_live(buffer) || (!capture && buffer != *buffers) ||
        !meo_string_equal(*entry, meo_string_literal(expected)))
        return 0;
    if (capture) *buffers = buffer;
    return 1;
}

/* This runs before the allocator reports failure and MEO unwinds the owners. */
static void check_collection_replacement_failure(void) {
    if (replacement_phase != 1 && replacement_phase != 3)
        return;
    const ReplacementEntry *key = NULL;
    const ReplacementEntry *value = replacement_value(&key);
    if (!check_replacement_entry(value, key ? 4 : 1, old_buffers, 0) ||
        (replacement_phase == 3 && !check_replacement_entry(key, 3, old_buffers + 1, 0))) {
        fputs("allocation failure changed the original collection entry\n", stderr);
        probe_exit(95);
    }
}

static void check_collection_replacement_checkpoint(size_t count, size_t size) {
    if (count != 1 || size != sizeof(MeoAllocation) + meo_class_5265706c6163656d656e74436865636b706f696e74_type.size)
        return;
    if (replacement_phase >= 4) {
        fputs("unexpected replacement checkpoint\n", stderr);
        probe_exit(95);
    }
    int map = replacement_phase >= 2;
    if (!(replacement_phase % 2)) {
        const MeoTypeInfo *type = map ? &meo_value_map_type : &meo_embedded_list_type;
        MeoOwner *owner = meo_owners;
        while (owner && (!owner->object || owner->object->type != type))
            owner = owner->previous;
        if (!owner) {
            fputs("replacement checkpoint requires a live collection\n", stderr);
            probe_exit(95);
        }
        replacement_collection = owner->object;
        const ReplacementEntry *key = NULL;
        const ReplacementEntry *value = replacement_value(&key);
        if (!check_replacement_entry(value, map ? 4 : 1, old_buffers, 1) ||
            (map && !check_replacement_entry(key, 3, old_buffers + 1, 1))) {
            fputs("replacement checkpoint could not capture the original buffers\n", stderr);
            probe_exit(95);
        }
        replacement_live = live_count;
        replacement_start = attempts + 1; /* Exclude this checkpoint allocation. */
    } else {
        /* Staging copies one string and, for Map, a second for the key. */
        size_t old_count = map ? 2 : 1;
        if (live_count != replacement_live || attempts - replacement_start != old_count) {
            fputs("unexpected allocation count after replacement\n", stderr);
            probe_exit(95);
        }
        /* The commit does not allocate, so none of these addresses can be reused yet. */
        for (size_t i = 0; i < old_count; ++i) {
            if (buffer_is_live(old_buffers[i])) {
                fputs("replacement did not free an original string buffer\n", stderr);
                probe_exit(95);
            }
        }
    }
    ++replacement_phase;
}
