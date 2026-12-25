#include <stddef.h>
typedef struct MeoMapEntry {
    uint64_t hash;
    size_t order;
    MeoObject *owned;
    MeoObject *owned_key;
} MeoMapEntry;

typedef struct MeoValueMap MeoValueMap;
typedef struct {
    size_t entry_size;
    uint64_t (*hash)(const void *, uint64_t);
    int (*equal)(const MeoMapEntry *, const void *);
    void (*drop)(MeoMapEntry *);
    size_t key_offset;
    MeoEmbedStatus (*copy_set_entry)(MeoValueMap *, const MeoMapEntry *);
    void (*rehome_set_entry)(MeoValueMap *, MeoMapEntry *);
    int is_set;
    MeoEmbedStatus (*observe_set_object)(MeoValueMap *, MeoObject *);
} MeoMapType;

struct MeoValueMap {
    MeoObject header;
    const MeoMapType *type;
    MeoMapEntry **table; /* Hash slots followed by an equally sized ordered array. */
    size_t count, used, capacity, active_iterators;
    MeoOwner *iterators;
    int constructing;
    uint64_t seed;
};

static int meo_map_iterating(MeoValueMap *map) {
    return map->active_iterators || meo_iterated_parent(&map->header, 0, 0);
}
static MeoMapEntry meo_map_deleted_entry;

static void meo_map_require(MeoEmbedStatus status) {
    if (status == MEO_EMBED_NO_MEMORY) meo_out_of_memory("MEO map allocation failed\n");
    if (status == MEO_EMBED_OK)
        return;
    fputs(status == MEO_EMBED_BOUNDS ? "MEO duplicate map key\n" :
          status == MEO_EMBED_MISSING ? "MEO map key does not exist\n" :
          status == MEO_EMBED_CONSTRUCTING ? "MEO cannot structurally modify a map during element construction\n" :
          status == MEO_EMBED_ITERATING ? "MEO cannot structurally modify a map during iteration\n" :
          status == MEO_EMBED_INVALID_WEAK ? "MEO cannot insert a null or expired weak reference\n" :
          status == MEO_EMBED_LIMIT ? "MEO map limit exceeded\n" :
          "MEO map allocation failed\n", stderr);
    meo_cleanup_and_exit();
}

static void meo_set_require(MeoEmbedStatus status) {
    if (status == MEO_EMBED_NO_MEMORY) meo_out_of_memory("MEO set allocation failed\n");
    if (status == MEO_EMBED_OK)
        return;
    fputs(status == MEO_EMBED_CONSTRUCTING ? "MEO cannot structurally modify a set during element construction\n" :
          status == MEO_EMBED_ITERATING ? "MEO cannot structurally modify a set during iteration\n" :
          status == MEO_EMBED_INVALID_WEAK ? "MEO cannot insert a null or expired weak reference\n" :
          status == MEO_EMBED_LIMIT ? "MEO set limit exceeded\n" :
          "MEO set allocation failed\n", stderr);
    meo_cleanup_and_exit();
}

static void meo_map_require_mutation(const MeoValueMap *map, MeoEmbedStatus status) {
    if (map->type->is_set)
        meo_set_require(status);
    else
        meo_map_require(status);
}

static uint64_t meo_map_seed(void) {
    uint64_t seed = 0;
#ifdef _WIN32
    typedef BOOLEAN (WINAPI *MeoRandom)(PVOID, ULONG);
    HMODULE library = LoadLibraryA("advapi32.dll");
    MeoRandom random = library ? (MeoRandom)GetProcAddress(library, "SystemFunction036") : NULL;
    int success = random && random(&seed, sizeof(seed));
    if (library)
        FreeLibrary(library);
#else
    FILE *random = fopen("/dev/urandom", "rb");
    int success = random && fread(&seed, sizeof(seed), 1, random) == 1;
    if (random)
        fclose(random);
#endif
    if (!success) {
        fputs("MEO could not initialize map hashing\n", stderr);
        meo_cleanup_and_exit();
    }
    return seed;
}

static uint64_t meo_map_mix(uint64_t seed, uint64_t value) {
    uint64_t hash = seed ^ value;
    hash = (hash ^ (hash >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    hash = (hash ^ (hash >> 27)) * UINT64_C(0x94d049bb133111eb);
    return hash ^ (hash >> 31);
}

static uint64_t meo_map_hash_text(uint64_t seed, MeoString text) {
    uint64_t hash = meo_map_mix(seed, text.length);
    for (size_t i = 0; i < text.length; ++i)
        hash = (hash ^ (unsigned char)text.bytes[i]) * UINT64_C(1099511628211);
    return meo_map_mix(seed, hash);
}

static MeoMapEntry **meo_map_ordered(const MeoValueMap *map) {
    return map->table + map->capacity;
}

static void meo_map_release_entries(MeoValueMap *map) {
    for (size_t i = 0; i < map->count; ++i) {
        MeoMapEntry *entry = meo_map_ordered(map)[i];
        map->type->drop(entry);
        free(entry);
    }
    free(map->table);
    map->table = NULL;
    map->count = map->used = map->capacity = 0;
}

static void meo_map_release_fields(MeoObject *object) {
    meo_map_release_entries((MeoValueMap *)object);
}

static const MeoTypeInfo meo_value_map_type = {sizeof(MeoValueMap), meo_map_release_fields};

static MeoValueMap *meo_map_new_owner(MeoOwner *owner, const MeoMapType *type) {
    uint64_t seed = meo_map_seed();
    MeoValueMap *map = meo_new_owner(owner, &meo_value_map_type);
    map->type = type;
    map->seed = seed;
    return map;
}

static MeoEmbedStatus meo_map_create_field(MeoObject *parent, MeoObject **slot, const MeoMapType *type) {
    uint64_t seed = meo_map_seed();
    MeoValueMap *map = (MeoValueMap *)meo_allocate_object(&meo_value_map_type);
    if (!map)
        return MEO_EMBED_NO_MEMORY;
    map->type = type;
    map->seed = seed;
    meo_commit_child(parent, slot, &map->header);
    return MEO_EMBED_OK;
}

/* The first tombstone can be reused only after verifying there is no equal key. */
static size_t meo_map_slot(const MeoValueMap *map, const void *key, uint64_t hash) {
    size_t mask = map->capacity - 1;
    size_t deleted = SIZE_MAX;
    size_t slot = (size_t)hash & mask;
    while (map->table[slot]) {
        MeoMapEntry *entry = map->table[slot];
        if (entry == &meo_map_deleted_entry) {
            if (deleted == SIZE_MAX)
                deleted = slot;
        } else if (entry->hash == hash && map->type->equal(entry, key)) {
            return slot;
        }
        slot = (slot + 1) & mask;
    }
    return deleted == SIZE_MAX ? slot : deleted;
}

static MeoMapEntry *meo_map_at(const MeoValueMap *map, const void *key) {
    if (!map->count)
        return NULL;
    MeoMapEntry *entry = map->table[meo_map_slot(map, key, map->type->hash(key, map->seed))];
    return entry == &meo_map_deleted_entry ? NULL : entry;
}

static MeoEmbedStatus meo_map_rehash(MeoValueMap *map, size_t capacity) {
    if (capacity > SIZE_MAX / sizeof(*map->table) / 2)
        return MEO_EMBED_LIMIT;
    MeoMapEntry **table = calloc(capacity * 2, sizeof(*table));
    if (!table)
        return MEO_EMBED_NO_MEMORY;
    for (size_t i = 0; i < map->count; ++i) {
        MeoMapEntry *entry = meo_map_ordered(map)[i];
        size_t slot = (size_t)entry->hash & (capacity - 1);
        while (table[slot])
            slot = (slot + 1) & (capacity - 1);
        table[slot] = entry;
        table[capacity + i] = entry;
    }
    free(map->table);
    map->table = table;
    map->capacity = capacity;
    map->used = map->count;
    return MEO_EMBED_OK;
}

/* On failure the caller keeps the staged key and value. */
static MeoEmbedStatus meo_map_put_entry(MeoValueMap *map, const void *key, MeoMapEntry *staged,
                                      int insert_only, MeoMapEntry **installed) {
    uint64_t hash = map->type->hash(key, map->seed);
    size_t slot = map->capacity ? meo_map_slot(map, key, hash) : 0;
    MeoMapEntry *old = map->capacity ? map->table[slot] : NULL;
    if (old && old != &meo_map_deleted_entry) {
        if (insert_only)
            return MEO_EMBED_BOUNDS;
        staged->hash = hash;
        staged->order = old->order;
        staged->owned_key = old->owned_key;
        map->type->drop(old);
        memcpy(old, staged, map->type->entry_size);
        *installed = old;
        return MEO_EMBED_OK;
    }
    if (meo_map_iterating(map))
        return MEO_EMBED_ITERATING;
    MeoMapEntry *entry = malloc(map->type->entry_size);
    if (!entry)
        return MEO_EMBED_NO_MEMORY;
    if (!map->capacity || map->used >= map->capacity / 2) {
        size_t capacity = map->capacity ? map->capacity : 8;
        if (map->count >= capacity / 2)
            capacity *= 2;
        MeoEmbedStatus status = meo_map_rehash(map, capacity);
        if (status != MEO_EMBED_OK) {
            free(entry);
            return status;
        }
        slot = meo_map_slot(map, key, hash);
    }
    staged->hash = hash;
    staged->order = map->count;
    memcpy(entry, staged, map->type->entry_size);
    if (!map->table[slot])
        ++map->used;
    map->table[slot] = entry;
    meo_map_ordered(map)[map->count++] = entry;
    *installed = entry;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_put(MeoValueMap *map, const void *key, MeoMapEntry *staged, int insert_only) {
    MeoMapEntry *installed;
    return meo_map_put_entry(map, key, staged, insert_only, &installed);
}

static MeoWeakEntry **meo_map_weak_slot(MeoMapEntry *entry, size_t offset) {
    return (MeoWeakEntry **)((unsigned char *)entry + offset);
}

static int meo_map_remove(MeoValueMap *map, const void *key);
static void meo_map_weak_expire(MeoWeakEntry *entry);

static void meo_map_link_weak(MeoValueMap *map, MeoMapEntry *installed, size_t offset,
                             MeoWeakEntry *entry, MeoWeakControl **owned) {
    meo_weak_entry_link(entry, owned, NULL, 0, meo_map_weak_slot(installed, offset));
    entry->collection = map;
    entry->map_entry = installed;
    entry->expire = meo_map_weak_expire;
}

static MeoEmbedStatus meo_map_put_weak(MeoValueMap *map, const void *key, MeoMapEntry *staged,
                                     int insert_only, size_t offset, MeoWeakControl **owned) {
    int live = meo_weak_target(*owned) != NULL;
    if (!live) {
        if (insert_only)
            return MEO_EMBED_INVALID_WEAK;
        meo_map_remove(map, key);
        meo_weak_release(*owned);
        *owned = NULL;
        return MEO_EMBED_OK;
    }
    MeoWeakEntry *entry = live ? malloc(sizeof(*entry)) : NULL;
    if (live && !entry)
        return MEO_EMBED_NO_MEMORY;
    MeoWeakEntry **slot = meo_map_weak_slot(staged, offset);
    *slot = entry;
    MeoMapEntry *installed;
    MeoEmbedStatus status = meo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status != MEO_EMBED_OK) {
        free(entry);
        *slot = NULL;
        return status;
    }
    meo_map_link_weak(map, installed, offset, entry, owned);
    *slot = NULL;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_put_weak_key(MeoValueMap *map, MeoMapEntry *staged,
                                         int insert_only, size_t offset, MeoWeakControl **owned) {
    if (!meo_weak_target(*owned))
        return MEO_EMBED_INVALID_WEAK;
    return meo_map_put_weak(map, owned, staged, insert_only, offset, owned);
}

static MeoEmbedStatus meo_map_put_weak_pair(MeoValueMap *map, MeoMapEntry *staged, int insert_only,
                                          size_t key_offset, MeoWeakControl **key,
                                          size_t value_offset, MeoWeakControl **value) {
    if (!meo_weak_target(*key))
        return MEO_EMBED_INVALID_WEAK;
    if (!meo_weak_target(*value)) {
        if (insert_only)
            return MEO_EMBED_INVALID_WEAK;
        meo_map_remove(map, key);
        return MEO_EMBED_OK;
    }
    MeoWeakEntry *key_entry = malloc(sizeof(*key_entry));
    if (!key_entry)
        return MEO_EMBED_NO_MEMORY;
    MeoWeakEntry *value_entry = malloc(sizeof(*value_entry));
    if (!value_entry) {
        free(key_entry);
        return MEO_EMBED_NO_MEMORY;
    }
    MeoWeakEntry **key_slot = meo_map_weak_slot(staged, key_offset);
    MeoWeakEntry **value_slot = meo_map_weak_slot(staged, value_offset);
    *key_slot = key_entry;
    *value_slot = value_entry;
    MeoMapEntry *installed;
    MeoEmbedStatus status = meo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status == MEO_EMBED_OK) {
        meo_map_link_weak(map, installed, key_offset, key_entry, key);
        meo_map_link_weak(map, installed, value_offset, value_entry, value);
    } else {
        free(key_entry);
        free(value_entry);
    }
    *key_slot = NULL;
    *value_slot = NULL;
    return status;
}

static MeoEmbedStatus meo_map_update_embedded_key(MeoValueMap *map, const void *key,
                                                 MeoMapEntry *staged, size_t weak_offset,
                                                 MeoWeakControl **weak_value) {
    if (map->constructing)
        return MEO_EMBED_CONSTRUCTING;
    if (!meo_map_at(map, key))
        return MEO_EMBED_MISSING;
    if (weak_value)
        return meo_map_put_weak(map, key, staged, 0, weak_offset, weak_value);
    return meo_map_put(map, key, staged, 0);
}

static void meo_map_end_construction(MeoObject *object, MeoOwner *owner) {
    (void)owner;
    ((MeoValueMap *)object)->constructing = 0;
}

static void meo_map_begin_construction(MeoOwner *owner, MeoWeakControl **weak) {
    MeoValueMap *map = (MeoValueMap *)meo_weak_target(*weak);
    meo_track_weak(owner, weak);
    map->constructing = 1;
    owner->end_observation = meo_map_end_construction;
}

static int meo_map_begin_construction_if_live(MeoOwner *owner, MeoWeakControl **weak) {
    if (!meo_weak_target(*weak)) {
        meo_weak_release(*weak);
        *weak = NULL;
        return 0;
    }
    meo_map_begin_construction(owner, weak);
    return 1;
}

static MeoEmbedStatus meo_map_check_embedded(MeoValueMap *map, const void *key, int replacing) {
    if (map->constructing)
        return MEO_EMBED_CONSTRUCTING;
    if (meo_map_iterating(map))
        return MEO_EMBED_ITERATING;
    int present = meo_map_at(map, key) != NULL;
    if (replacing && !present)
        return MEO_EMBED_MISSING;
    if (!replacing && present)
        return MEO_EMBED_BOUNDS;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_put_embedded(MeoValueMap *map, const void *key, MeoMapEntry *staged,
                                         MeoOwner *child_owner, int replacing) {
    MeoEmbedStatus status = meo_map_check_embedded(map, key, replacing);
    if (status != MEO_EMBED_OK)
        return status;
    MeoObject *old = replacing ? meo_map_at(map, key)->owned : NULL;
    staged->owned = child_owner->object;
    status = meo_map_put(map, key, staged, !replacing);
    if (status != MEO_EMBED_OK)
        return status;
    meo_link_child(&map->header, child_owner->object);
    meo_disarm_owner(child_owner);
    if (old)
        meo_destroy_subtree(old);
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_check_embedded_key(MeoValueMap *map) {
    if (map->constructing)
        return MEO_EMBED_CONSTRUCTING;
    if (meo_map_iterating(map))
        return MEO_EMBED_ITERATING;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_put_embedded_key(MeoValueMap *map, const void *key,
                                              MeoMapEntry *staged, MeoOwner *key_owner,
                                              MeoOwner *value_owner, int insert_only) {
    MeoEmbedStatus status = meo_map_check_embedded_key(map);
    if (status != MEO_EMBED_OK)
        return status;
    staged->owned_key = key_owner->object;
    staged->owned = value_owner ? value_owner->object : NULL;
    MeoMapEntry *installed;
    status = meo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status != MEO_EMBED_OK)
        return status;
    meo_link_child(&map->header, key_owner->object);
    meo_disarm_owner_any(key_owner);
    if (value_owner) {
        meo_link_child(&map->header, value_owner->object);
        meo_disarm_owner(value_owner);
    }
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_put_embedded_key_weak(MeoValueMap *map, const void *key,
                                                   MeoMapEntry *staged, MeoOwner *key_owner,
                                                   size_t offset, MeoWeakControl **value) {
    MeoEmbedStatus status = meo_map_check_embedded_key(map);
    if (status != MEO_EMBED_OK)
        return status;
    if (!meo_weak_target(*value))
        return MEO_EMBED_INVALID_WEAK;
    staged->owned_key = key_owner->object;
    status = meo_map_put_weak(map, key, staged, 1, offset, value);
    if (status != MEO_EMBED_OK)
        return status;
    meo_link_child(&map->header, key_owner->object);
    meo_disarm_owner_any(key_owner);
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_set_add_embedded(MeoValueMap *set, const void *key,
                                          MeoMapEntry *staged, MeoOwner *key_owner,
                                          uint8_t *added) {
    *added = 0;
    MeoEmbedStatus status = meo_map_check_embedded_key(set);
    if (status != MEO_EMBED_OK)
        return status;
    staged->owned_key = key_owner->object;
    MeoMapEntry *installed;
    status = meo_map_put_entry(set, key, staged, 1, &installed);
    if (status == MEO_EMBED_BOUNDS)
        return MEO_EMBED_OK;
    if (status != MEO_EMBED_OK)
        return status;
    meo_link_child(&set->header, key_owner->object);
    meo_disarm_owner_any(key_owner);
    *added = 1;
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_map_check_weak_embedded(MeoValueMap *map, MeoWeakControl **key, int replacing) {
    if (!meo_weak_target(*key))
        return MEO_EMBED_INVALID_WEAK;
    return meo_map_check_embedded(map, key, replacing);
}

/* On failure both the staged weak key and child owner remain with the caller. */
static MeoEmbedStatus meo_map_put_weak_embedded(MeoValueMap *map, MeoMapEntry *staged,
                                              size_t offset, MeoWeakControl **key,
                                              MeoOwner *child_owner, int replacing) {
    MeoEmbedStatus status = meo_map_check_weak_embedded(map, key, replacing);
    if (status != MEO_EMBED_OK)
        return status;
    MeoWeakEntry *entry = malloc(sizeof(*entry));
    if (!entry)
        return MEO_EMBED_NO_MEMORY;
    MeoObject *old = replacing ? meo_map_at(map, key)->owned : NULL;
    MeoWeakEntry **slot = meo_map_weak_slot(staged, offset);
    *slot = entry;
    staged->owned = child_owner->object;
    MeoMapEntry *installed;
    status = meo_map_put_entry(map, key, staged, !replacing, &installed);
    if (status != MEO_EMBED_OK) {
        free(entry);
        *slot = NULL;
        return status;
    }
    meo_map_link_weak(map, installed, offset, entry, key);
    *slot = NULL;
    meo_link_child(&map->header, child_owner->object);
    meo_disarm_owner(child_owner);
    if (old)
        meo_destroy_subtree(old);
    return MEO_EMBED_OK;
}

static void meo_map_drop_slot(MeoValueMap *map, size_t slot) {
    MeoMapEntry *entry = map->table[slot];
    MeoObject *owned = entry->owned;
    MeoObject *owned_key = entry->owned_key;
    map->table[slot] = &meo_map_deleted_entry;
    map->type->drop(entry);
    free(entry);
    if (owned) meo_unlink(meo_allocation(owned));
    if (owned_key) meo_unlink(meo_allocation(owned_key));
    if (owned)
        meo_destroy_subtree(owned);
    if (owned_key)
        meo_destroy_subtree(owned_key);
}

static void meo_map_weak_expire(MeoWeakEntry *weak) {
    MeoValueMap *map = weak->collection;
    MeoMapEntry *entry = weak->map_entry;
    size_t index = entry->order;
    size_t slot = (size_t)entry->hash & (map->capacity - 1);
    while (map->table[slot] != entry)
        slot = (slot + 1) & (map->capacity - 1);
    *weak->map_slot = NULL;
    meo_iterated_parent(&map->header, 1, 0);
    meo_adjust_iterators(map->iterators, index);
    MeoMapEntry **ordered = meo_map_ordered(map);
    --map->count;
    memmove(ordered + index, ordered + index + 1, (map->count - index) * sizeof(*ordered));
    for (size_t i = index; i < map->count; ++i)
        ordered[i]->order = i;
    ordered[map->count] = NULL;
    map->table[slot] = &meo_map_deleted_entry;
    MeoObject *owned = entry->owned;
    MeoObject *owned_key = entry->owned_key;
    if (owned)
        meo_schedule_expired_subtree(owned);
    if (owned_key)
        meo_schedule_expired_subtree(owned_key);
    map->type->drop(entry);
    free(entry);
}

static int meo_map_remove(MeoValueMap *map, const void *key) {
    if (!map->count)
        return 0;
    size_t slot = meo_map_slot(map, key, map->type->hash(key, map->seed));
    MeoMapEntry *entry = map->table[slot];
    if (!entry || entry == &meo_map_deleted_entry)
        return 0;
    if (map->constructing)
        meo_map_require_mutation(map, MEO_EMBED_CONSTRUCTING);
    if (meo_map_iterating(map))
        meo_map_require_mutation(map, MEO_EMBED_ITERATING);
    size_t index = entry->order;
    MeoMapEntry **ordered = meo_map_ordered(map);
    --map->count;
    memmove(ordered + index, ordered + index + 1, (map->count - index) * sizeof(*ordered));
    for (size_t i = index; i < map->count; ++i)
        ordered[i]->order = i;
    ordered[map->count] = NULL;
    meo_map_drop_slot(map, slot);
    return 1;
}

static int64_t meo_map_remove_expired(MeoValueMap *map, size_t offset) {
    if (!map->count)
        return 0;
    MeoMapEntry **ordered = meo_map_ordered(map);
    size_t kept = 0, mask = map->capacity - 1;
    for (size_t i = 0; i < map->count; ++i) {
        MeoMapEntry *entry = ordered[i];
        if (!*meo_map_weak_slot(entry, offset)) {
            if (meo_map_iterating(map))
                meo_map_require(MEO_EMBED_ITERATING);
            size_t slot = (size_t)entry->hash & mask;
            while (map->table[slot] != entry)
                slot = (slot + 1) & mask;
            meo_map_drop_slot(map, slot);
        } else {
            entry->order = kept;
            ordered[kept++] = entry;
        }
    }
    size_t removed = map->count - kept;
    memset(ordered + kept, 0, removed * sizeof(*ordered));
    map->count = kept;
    return (int64_t)removed;
}

static void meo_map_clear(MeoValueMap *map) {
    if (map->constructing)
        meo_map_require_mutation(map, MEO_EMBED_CONSTRUCTING);
    if (meo_map_iterating(map))
        meo_map_require_mutation(map, MEO_EMBED_ITERATING);
    MeoMapEntry **table = map->table;
    MeoMapEntry **ordered = table ? table + map->capacity : NULL;
    size_t count = map->count;
    const MeoMapType *type = map->type;
    map->table = NULL;
    map->count = map->used = map->capacity = 0;
    for (size_t i = 0; i < count; ++i) {
        MeoObject *child = ordered[i]->owned;
        MeoObject *key = ordered[i]->owned_key;
        if (child) meo_unlink(meo_allocation(child));
        if (key) meo_unlink(meo_allocation(key));
        type->drop(ordered[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        MeoObject *child = ordered[i]->owned;
        if (child)
            meo_invalidate_subtree(meo_allocation(child));
        MeoObject *key = ordered[i]->owned_key;
        if (key)
            meo_invalidate_subtree(meo_allocation(key));
    }
    for (size_t i = 0; i < count; ++i) {
        MeoObject *child = ordered[i]->owned;
        if (child)
            meo_reclaim_subtree(meo_allocation(child));
        MeoObject *key = ordered[i]->owned_key;
        if (key)
            meo_reclaim_subtree(meo_allocation(key));
        free(ordered[i]);
    }
    free(table);
}

static MeoEmbedStatus meo_set_add(MeoValueMap *set, const void *key, MeoMapEntry *entry, uint8_t *added) {
    MeoEmbedStatus status = meo_map_put(set, key, entry, 1);
    *added = status == MEO_EMBED_OK;
    return status == MEO_EMBED_BOUNDS ? MEO_EMBED_OK : status;
}

static MeoEmbedStatus meo_set_add_weak(MeoValueMap *set, MeoMapEntry *staged, size_t offset,
                                     MeoWeakControl **owned, uint8_t *added) {
    *added = 0;
    if (!meo_weak_target(*owned))
        return MEO_EMBED_INVALID_WEAK;
    if (meo_map_at(set, owned))
        return MEO_EMBED_OK;
    MeoEmbedStatus status = meo_map_put_weak(set, owned, staged, 1, offset, owned);
    *added = status == MEO_EMBED_OK;
    return status;
}

typedef enum { MEO_SET_UNION, MEO_SET_INTERSECTION, MEO_SET_DIFFERENCE } MeoSetOperation;

static const void *meo_set_key(const MeoValueMap *set, const MeoMapEntry *entry) {
    return (const unsigned char *)entry + set->type->key_offset;
}

static MeoEmbedStatus meo_set_copy_matching(MeoValueMap *result, const MeoValueMap *source,
                                          const MeoValueMap *other, int include, int filter, int observe) {
    for (size_t i = 0; i < source->count; ++i) {
        MeoMapEntry *entry = meo_map_ordered(source)[i];
        if (filter && ((meo_map_at(other, meo_set_key(source, entry)) != NULL) != include))
            continue;
        MeoEmbedStatus status = observe ?
            result->type->observe_set_object(result, *(MeoObject * const *)meo_set_key(source, entry)) :
            result->type->copy_set_entry(result, entry);
        if (status != MEO_EMBED_OK)
            return status;
    }
    return MEO_EMBED_OK;
}

static MeoEmbedStatus meo_set_combine_impl(const MeoValueMap *left, const MeoValueMap *right,
                                         MeoValueMap *destination, MeoSetOperation operation, int observe) {
    if (meo_map_iterating(destination))
        return MEO_EMBED_ITERATING;
    MeoOwner owner;
    MeoValueMap *result = meo_map_new_owner(&owner, destination->type);
    MeoEmbedStatus status = meo_set_copy_matching(result, left, right,
        operation == MEO_SET_INTERSECTION, operation != MEO_SET_UNION, observe);
    if (status == MEO_EMBED_OK && operation == MEO_SET_UNION)
        status = meo_set_copy_matching(result, right, left, 0, 1, observe);
    if (status == MEO_EMBED_OK) {
        meo_map_release_entries(destination);
        destination->table = result->table;
        destination->count = result->count;
        destination->used = result->used;
        destination->capacity = result->capacity;
        destination->seed = result->seed;
        if (destination->type->rehome_set_entry)
            for (size_t i = 0; i < destination->count; ++i)
                destination->type->rehome_set_entry(destination, meo_map_ordered(destination)[i]);
        result->table = NULL;
        result->count = 0;
    }
    meo_release_owner();
    return status;
}

static MeoEmbedStatus meo_set_combine(const MeoValueMap *left, const MeoValueMap *right,
                                    MeoValueMap *destination, MeoSetOperation operation) {
    return meo_set_combine_impl(left, right, destination, operation, 0);
}

static MeoEmbedStatus meo_set_combine_embedded(const MeoValueMap *left, const MeoValueMap *right,
                                             MeoValueMap *destination, MeoSetOperation operation) {
    return meo_set_combine_impl(left, right, destination, operation, 1);
}

static void meo_map_end_iteration(MeoObject *object, MeoOwner *entry) {
    --((MeoValueMap *)object)->active_iterators;
    meo_unlink_iterator(entry);
}

static void meo_map_begin_iteration(MeoOwner *entry, MeoWeakControl **slot, size_t *position) {
    MeoValueMap *map = (MeoValueMap *)meo_weak_target(*slot);
    meo_track_weak(entry, slot);
    if (map) {
        if (map->active_iterators == SIZE_MAX)
            meo_map_require(MEO_EMBED_LIMIT);
        ++map->active_iterators;
        meo_link_iterator(&map->iterators, entry, position);
        entry->end_observation = meo_map_end_iteration;
    }
}
