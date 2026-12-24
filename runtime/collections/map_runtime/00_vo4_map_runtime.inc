#include <stddef.h>
typedef struct VoMapEntry {
    uint64_t hash;
    size_t order;
    VoObject *owned;
    VoObject *owned_key;
} VoMapEntry;

typedef struct VoValueMap VoValueMap;
typedef struct {
    size_t entry_size;
    uint64_t (*hash)(const void *, uint64_t);
    int (*equal)(const VoMapEntry *, const void *);
    void (*drop)(VoMapEntry *);
    size_t key_offset;
    VoEmbedStatus (*copy_set_entry)(VoValueMap *, const VoMapEntry *);
    void (*rehome_set_entry)(VoValueMap *, VoMapEntry *);
    int is_set;
    VoEmbedStatus (*observe_set_object)(VoValueMap *, VoObject *);
} VoMapType;

struct VoValueMap {
    VoObject header;
    const VoMapType *type;
    VoMapEntry **table; /* Hash slots followed by an equally sized ordered array. */
    size_t count, used, capacity, active_iterators;
    VoOwner *iterators;
    int constructing;
    uint64_t seed;
};

static int vo_map_iterating(VoValueMap *map) {
    return map->active_iterators || vo_iterated_parent(&map->header, 0, 0);
}
static VoMapEntry vo_map_deleted_entry;

static void vo_map_require(VoEmbedStatus status) {
    if (status == VO_EMBED_NO_MEMORY) vo_out_of_memory("VO4 map allocation failed\n");
    if (status == VO_EMBED_OK)
        return;
    fputs(status == VO_EMBED_BOUNDS ? "VO4 duplicate map key\n" :
          status == VO_EMBED_MISSING ? "VO4 map key does not exist\n" :
          status == VO_EMBED_CONSTRUCTING ? "VO4 cannot structurally modify a map during element construction\n" :
          status == VO_EMBED_ITERATING ? "VO4 cannot structurally modify a map during iteration\n" :
          status == VO_EMBED_INVALID_WEAK ? "VO4 cannot insert a null or expired weak reference\n" :
          status == VO_EMBED_LIMIT ? "VO4 map limit exceeded\n" :
          "VO4 map allocation failed\n", stderr);
    vo_cleanup_and_exit();
}

static void vo_set_require(VoEmbedStatus status) {
    if (status == VO_EMBED_NO_MEMORY) vo_out_of_memory("VO4 set allocation failed\n");
    if (status == VO_EMBED_OK)
        return;
    fputs(status == VO_EMBED_CONSTRUCTING ? "VO4 cannot structurally modify a set during element construction\n" :
          status == VO_EMBED_ITERATING ? "VO4 cannot structurally modify a set during iteration\n" :
          status == VO_EMBED_INVALID_WEAK ? "VO4 cannot insert a null or expired weak reference\n" :
          status == VO_EMBED_LIMIT ? "VO4 set limit exceeded\n" :
          "VO4 set allocation failed\n", stderr);
    vo_cleanup_and_exit();
}

static void vo_map_require_mutation(const VoValueMap *map, VoEmbedStatus status) {
    if (map->type->is_set)
        vo_set_require(status);
    else
        vo_map_require(status);
}

static uint64_t vo_map_seed(void) {
    uint64_t seed = 0;
#ifdef _WIN32
    typedef BOOLEAN (WINAPI *VoRandom)(PVOID, ULONG);
    HMODULE library = LoadLibraryA("advapi32.dll");
    VoRandom random = library ? (VoRandom)GetProcAddress(library, "SystemFunction036") : NULL;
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
        fputs("VO4 could not initialize map hashing\n", stderr);
        vo_cleanup_and_exit();
    }
    return seed;
}

static uint64_t vo_map_mix(uint64_t seed, uint64_t value) {
    uint64_t hash = seed ^ value;
    hash = (hash ^ (hash >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    hash = (hash ^ (hash >> 27)) * UINT64_C(0x94d049bb133111eb);
    return hash ^ (hash >> 31);
}

static uint64_t vo_map_hash_text(uint64_t seed, VoString text) {
    uint64_t hash = vo_map_mix(seed, text.length);
    for (size_t i = 0; i < text.length; ++i)
        hash = (hash ^ (unsigned char)text.bytes[i]) * UINT64_C(1099511628211);
    return vo_map_mix(seed, hash);
}

static VoMapEntry **vo_map_ordered(const VoValueMap *map) {
    return map->table + map->capacity;
}

static void vo_map_release_entries(VoValueMap *map) {
    for (size_t i = 0; i < map->count; ++i) {
        VoMapEntry *entry = vo_map_ordered(map)[i];
        map->type->drop(entry);
        free(entry);
    }
    free(map->table);
    map->table = NULL;
    map->count = map->used = map->capacity = 0;
}

static void vo_map_release_fields(VoObject *object) {
    vo_map_release_entries((VoValueMap *)object);
}

static const VoTypeInfo vo_value_map_type = {sizeof(VoValueMap), vo_map_release_fields};

static VoValueMap *vo_map_new_owner(VoOwner *owner, const VoMapType *type) {
    uint64_t seed = vo_map_seed();
    VoValueMap *map = vo_new_owner(owner, &vo_value_map_type);
    map->type = type;
    map->seed = seed;
    return map;
}

static VoEmbedStatus vo_map_create_field(VoObject *parent, VoObject **slot, const VoMapType *type) {
    uint64_t seed = vo_map_seed();
    VoValueMap *map = (VoValueMap *)vo_allocate_object(&vo_value_map_type);
    if (!map)
        return VO_EMBED_NO_MEMORY;
    map->type = type;
    map->seed = seed;
    vo_commit_child(parent, slot, &map->header);
    return VO_EMBED_OK;
}

/* The first tombstone can be reused only after verifying there is no equal key. */
static size_t vo_map_slot(const VoValueMap *map, const void *key, uint64_t hash) {
    size_t mask = map->capacity - 1;
    size_t deleted = SIZE_MAX;
    size_t slot = (size_t)hash & mask;
    while (map->table[slot]) {
        VoMapEntry *entry = map->table[slot];
        if (entry == &vo_map_deleted_entry) {
            if (deleted == SIZE_MAX)
                deleted = slot;
        } else if (entry->hash == hash && map->type->equal(entry, key)) {
            return slot;
        }
        slot = (slot + 1) & mask;
    }
    return deleted == SIZE_MAX ? slot : deleted;
}

static VoMapEntry *vo_map_at(const VoValueMap *map, const void *key) {
    if (!map->count)
        return NULL;
    VoMapEntry *entry = map->table[vo_map_slot(map, key, map->type->hash(key, map->seed))];
    return entry == &vo_map_deleted_entry ? NULL : entry;
}

static VoEmbedStatus vo_map_rehash(VoValueMap *map, size_t capacity) {
    if (capacity > SIZE_MAX / sizeof(*map->table) / 2)
        return VO_EMBED_LIMIT;
    VoMapEntry **table = calloc(capacity * 2, sizeof(*table));
    if (!table)
        return VO_EMBED_NO_MEMORY;
    for (size_t i = 0; i < map->count; ++i) {
        VoMapEntry *entry = vo_map_ordered(map)[i];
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
    return VO_EMBED_OK;
}

/* On failure the caller keeps the staged key and value. */
static VoEmbedStatus vo_map_put_entry(VoValueMap *map, const void *key, VoMapEntry *staged,
                                      int insert_only, VoMapEntry **installed) {
    uint64_t hash = map->type->hash(key, map->seed);
    size_t slot = map->capacity ? vo_map_slot(map, key, hash) : 0;
    VoMapEntry *old = map->capacity ? map->table[slot] : NULL;
    if (old && old != &vo_map_deleted_entry) {
        if (insert_only)
            return VO_EMBED_BOUNDS;
        staged->hash = hash;
        staged->order = old->order;
        staged->owned_key = old->owned_key;
        map->type->drop(old);
        memcpy(old, staged, map->type->entry_size);
        *installed = old;
        return VO_EMBED_OK;
    }
    if (vo_map_iterating(map))
        return VO_EMBED_ITERATING;
    VoMapEntry *entry = malloc(map->type->entry_size);
    if (!entry)
        return VO_EMBED_NO_MEMORY;
    if (!map->capacity || map->used >= map->capacity / 2) {
        size_t capacity = map->capacity ? map->capacity : 8;
        if (map->count >= capacity / 2)
            capacity *= 2;
        VoEmbedStatus status = vo_map_rehash(map, capacity);
        if (status != VO_EMBED_OK) {
            free(entry);
            return status;
        }
        slot = vo_map_slot(map, key, hash);
    }
    staged->hash = hash;
    staged->order = map->count;
    memcpy(entry, staged, map->type->entry_size);
    if (!map->table[slot])
        ++map->used;
    map->table[slot] = entry;
    vo_map_ordered(map)[map->count++] = entry;
    *installed = entry;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_put(VoValueMap *map, const void *key, VoMapEntry *staged, int insert_only) {
    VoMapEntry *installed;
    return vo_map_put_entry(map, key, staged, insert_only, &installed);
}

static VoWeakEntry **vo_map_weak_slot(VoMapEntry *entry, size_t offset) {
    return (VoWeakEntry **)((unsigned char *)entry + offset);
}

static int vo_map_remove(VoValueMap *map, const void *key);
static void vo_map_weak_expire(VoWeakEntry *entry);

static void vo_map_link_weak(VoValueMap *map, VoMapEntry *installed, size_t offset,
                             VoWeakEntry *entry, VoWeakControl **owned) {
    vo_weak_entry_link(entry, owned, NULL, 0, vo_map_weak_slot(installed, offset));
    entry->collection = map;
    entry->map_entry = installed;
    entry->expire = vo_map_weak_expire;
}

static VoEmbedStatus vo_map_put_weak(VoValueMap *map, const void *key, VoMapEntry *staged,
                                     int insert_only, size_t offset, VoWeakControl **owned) {
    int live = vo_weak_target(*owned) != NULL;
    if (!live) {
        if (insert_only)
            return VO_EMBED_INVALID_WEAK;
        vo_map_remove(map, key);
        vo_weak_release(*owned);
        *owned = NULL;
        return VO_EMBED_OK;
    }
    VoWeakEntry *entry = live ? malloc(sizeof(*entry)) : NULL;
    if (live && !entry)
        return VO_EMBED_NO_MEMORY;
    VoWeakEntry **slot = vo_map_weak_slot(staged, offset);
    *slot = entry;
    VoMapEntry *installed;
    VoEmbedStatus status = vo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status != VO_EMBED_OK) {
        free(entry);
        *slot = NULL;
        return status;
    }
    vo_map_link_weak(map, installed, offset, entry, owned);
    *slot = NULL;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_put_weak_key(VoValueMap *map, VoMapEntry *staged,
                                         int insert_only, size_t offset, VoWeakControl **owned) {
    if (!vo_weak_target(*owned))
        return VO_EMBED_INVALID_WEAK;
    return vo_map_put_weak(map, owned, staged, insert_only, offset, owned);
}

static VoEmbedStatus vo_map_put_weak_pair(VoValueMap *map, VoMapEntry *staged, int insert_only,
                                          size_t key_offset, VoWeakControl **key,
                                          size_t value_offset, VoWeakControl **value) {
    if (!vo_weak_target(*key))
        return VO_EMBED_INVALID_WEAK;
    if (!vo_weak_target(*value)) {
        if (insert_only)
            return VO_EMBED_INVALID_WEAK;
        vo_map_remove(map, key);
        return VO_EMBED_OK;
    }
    VoWeakEntry *key_entry = malloc(sizeof(*key_entry));
    if (!key_entry)
        return VO_EMBED_NO_MEMORY;
    VoWeakEntry *value_entry = malloc(sizeof(*value_entry));
    if (!value_entry) {
        free(key_entry);
        return VO_EMBED_NO_MEMORY;
    }
    VoWeakEntry **key_slot = vo_map_weak_slot(staged, key_offset);
    VoWeakEntry **value_slot = vo_map_weak_slot(staged, value_offset);
    *key_slot = key_entry;
    *value_slot = value_entry;
    VoMapEntry *installed;
    VoEmbedStatus status = vo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status == VO_EMBED_OK) {
        vo_map_link_weak(map, installed, key_offset, key_entry, key);
        vo_map_link_weak(map, installed, value_offset, value_entry, value);
    } else {
        free(key_entry);
        free(value_entry);
    }
    *key_slot = NULL;
    *value_slot = NULL;
    return status;
}

static VoEmbedStatus vo_map_update_embedded_key(VoValueMap *map, const void *key,
                                                 VoMapEntry *staged, size_t weak_offset,
                                                 VoWeakControl **weak_value) {
    if (map->constructing)
        return VO_EMBED_CONSTRUCTING;
    if (!vo_map_at(map, key))
        return VO_EMBED_MISSING;
    if (weak_value)
        return vo_map_put_weak(map, key, staged, 0, weak_offset, weak_value);
    return vo_map_put(map, key, staged, 0);
}

static void vo_map_end_construction(VoObject *object, VoOwner *owner) {
    (void)owner;
    ((VoValueMap *)object)->constructing = 0;
}

static void vo_map_begin_construction(VoOwner *owner, VoWeakControl **weak) {
    VoValueMap *map = (VoValueMap *)vo_weak_target(*weak);
    vo_track_weak(owner, weak);
    map->constructing = 1;
    owner->end_observation = vo_map_end_construction;
}

static int vo_map_begin_construction_if_live(VoOwner *owner, VoWeakControl **weak) {
    if (!vo_weak_target(*weak)) {
        vo_weak_release(*weak);
        *weak = NULL;
        return 0;
    }
    vo_map_begin_construction(owner, weak);
    return 1;
}

static VoEmbedStatus vo_map_check_embedded(VoValueMap *map, const void *key, int replacing) {
    if (map->constructing)
        return VO_EMBED_CONSTRUCTING;
    if (vo_map_iterating(map))
        return VO_EMBED_ITERATING;
    int present = vo_map_at(map, key) != NULL;
    if (replacing && !present)
        return VO_EMBED_MISSING;
    if (!replacing && present)
        return VO_EMBED_BOUNDS;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_put_embedded(VoValueMap *map, const void *key, VoMapEntry *staged,
                                         VoOwner *child_owner, int replacing) {
    VoEmbedStatus status = vo_map_check_embedded(map, key, replacing);
    if (status != VO_EMBED_OK)
        return status;
    VoObject *old = replacing ? vo_map_at(map, key)->owned : NULL;
    staged->owned = child_owner->object;
    status = vo_map_put(map, key, staged, !replacing);
    if (status != VO_EMBED_OK)
        return status;
    vo_link_child(&map->header, child_owner->object);
    vo_disarm_owner(child_owner);
    if (old)
        vo_destroy_subtree(old);
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_check_embedded_key(VoValueMap *map) {
    if (map->constructing)
        return VO_EMBED_CONSTRUCTING;
    if (vo_map_iterating(map))
        return VO_EMBED_ITERATING;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_put_embedded_key(VoValueMap *map, const void *key,
                                              VoMapEntry *staged, VoOwner *key_owner,
                                              VoOwner *value_owner, int insert_only) {
    VoEmbedStatus status = vo_map_check_embedded_key(map);
    if (status != VO_EMBED_OK)
        return status;
    staged->owned_key = key_owner->object;
    staged->owned = value_owner ? value_owner->object : NULL;
    VoMapEntry *installed;
    status = vo_map_put_entry(map, key, staged, insert_only, &installed);
    if (status != VO_EMBED_OK)
        return status;
    vo_link_child(&map->header, key_owner->object);
    vo_disarm_owner_any(key_owner);
    if (value_owner) {
        vo_link_child(&map->header, value_owner->object);
        vo_disarm_owner(value_owner);
    }
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_put_embedded_key_weak(VoValueMap *map, const void *key,
                                                   VoMapEntry *staged, VoOwner *key_owner,
                                                   size_t offset, VoWeakControl **value) {
    VoEmbedStatus status = vo_map_check_embedded_key(map);
    if (status != VO_EMBED_OK)
        return status;
    if (!vo_weak_target(*value))
        return VO_EMBED_INVALID_WEAK;
    staged->owned_key = key_owner->object;
    status = vo_map_put_weak(map, key, staged, 1, offset, value);
    if (status != VO_EMBED_OK)
        return status;
    vo_link_child(&map->header, key_owner->object);
    vo_disarm_owner_any(key_owner);
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_set_add_embedded(VoValueMap *set, const void *key,
                                          VoMapEntry *staged, VoOwner *key_owner,
                                          uint8_t *added) {
    *added = 0;
    VoEmbedStatus status = vo_map_check_embedded_key(set);
    if (status != VO_EMBED_OK)
        return status;
    staged->owned_key = key_owner->object;
    VoMapEntry *installed;
    status = vo_map_put_entry(set, key, staged, 1, &installed);
    if (status == VO_EMBED_BOUNDS)
        return VO_EMBED_OK;
    if (status != VO_EMBED_OK)
        return status;
    vo_link_child(&set->header, key_owner->object);
    vo_disarm_owner_any(key_owner);
    *added = 1;
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_map_check_weak_embedded(VoValueMap *map, VoWeakControl **key, int replacing) {
    if (!vo_weak_target(*key))
        return VO_EMBED_INVALID_WEAK;
    return vo_map_check_embedded(map, key, replacing);
}

/* On failure both the staged weak key and child owner remain with the caller. */
static VoEmbedStatus vo_map_put_weak_embedded(VoValueMap *map, VoMapEntry *staged,
                                              size_t offset, VoWeakControl **key,
                                              VoOwner *child_owner, int replacing) {
    VoEmbedStatus status = vo_map_check_weak_embedded(map, key, replacing);
    if (status != VO_EMBED_OK)
        return status;
    VoWeakEntry *entry = malloc(sizeof(*entry));
    if (!entry)
        return VO_EMBED_NO_MEMORY;
    VoObject *old = replacing ? vo_map_at(map, key)->owned : NULL;
    VoWeakEntry **slot = vo_map_weak_slot(staged, offset);
    *slot = entry;
    staged->owned = child_owner->object;
    VoMapEntry *installed;
    status = vo_map_put_entry(map, key, staged, !replacing, &installed);
    if (status != VO_EMBED_OK) {
        free(entry);
        *slot = NULL;
        return status;
    }
    vo_map_link_weak(map, installed, offset, entry, key);
    *slot = NULL;
    vo_link_child(&map->header, child_owner->object);
    vo_disarm_owner(child_owner);
    if (old)
        vo_destroy_subtree(old);
    return VO_EMBED_OK;
}

static void vo_map_drop_slot(VoValueMap *map, size_t slot) {
    VoMapEntry *entry = map->table[slot];
    VoObject *owned = entry->owned;
    VoObject *owned_key = entry->owned_key;
    map->table[slot] = &vo_map_deleted_entry;
    map->type->drop(entry);
    free(entry);
    if (owned) vo_unlink(vo_allocation(owned));
    if (owned_key) vo_unlink(vo_allocation(owned_key));
    if (owned)
        vo_destroy_subtree(owned);
    if (owned_key)
        vo_destroy_subtree(owned_key);
}

static void vo_map_weak_expire(VoWeakEntry *weak) {
    VoValueMap *map = weak->collection;
    VoMapEntry *entry = weak->map_entry;
    size_t index = entry->order;
    size_t slot = (size_t)entry->hash & (map->capacity - 1);
    while (map->table[slot] != entry)
        slot = (slot + 1) & (map->capacity - 1);
    *weak->map_slot = NULL;
    vo_iterated_parent(&map->header, 1, 0);
    vo_adjust_iterators(map->iterators, index);
    VoMapEntry **ordered = vo_map_ordered(map);
    --map->count;
    memmove(ordered + index, ordered + index + 1, (map->count - index) * sizeof(*ordered));
    for (size_t i = index; i < map->count; ++i)
        ordered[i]->order = i;
    ordered[map->count] = NULL;
    map->table[slot] = &vo_map_deleted_entry;
    VoObject *owned = entry->owned;
    VoObject *owned_key = entry->owned_key;
    if (owned)
        vo_schedule_expired_subtree(owned);
    if (owned_key)
        vo_schedule_expired_subtree(owned_key);
    map->type->drop(entry);
    free(entry);
}

static int vo_map_remove(VoValueMap *map, const void *key) {
    if (!map->count)
        return 0;
    size_t slot = vo_map_slot(map, key, map->type->hash(key, map->seed));
    VoMapEntry *entry = map->table[slot];
    if (!entry || entry == &vo_map_deleted_entry)
        return 0;
    if (map->constructing)
        vo_map_require_mutation(map, VO_EMBED_CONSTRUCTING);
    if (vo_map_iterating(map))
        vo_map_require_mutation(map, VO_EMBED_ITERATING);
    size_t index = entry->order;
    VoMapEntry **ordered = vo_map_ordered(map);
    --map->count;
    memmove(ordered + index, ordered + index + 1, (map->count - index) * sizeof(*ordered));
    for (size_t i = index; i < map->count; ++i)
        ordered[i]->order = i;
    ordered[map->count] = NULL;
    vo_map_drop_slot(map, slot);
    return 1;
}

static int64_t vo_map_remove_expired(VoValueMap *map, size_t offset) {
    if (!map->count)
        return 0;
    VoMapEntry **ordered = vo_map_ordered(map);
    size_t kept = 0, mask = map->capacity - 1;
    for (size_t i = 0; i < map->count; ++i) {
        VoMapEntry *entry = ordered[i];
        if (!*vo_map_weak_slot(entry, offset)) {
            if (vo_map_iterating(map))
                vo_map_require(VO_EMBED_ITERATING);
            size_t slot = (size_t)entry->hash & mask;
            while (map->table[slot] != entry)
                slot = (slot + 1) & mask;
            vo_map_drop_slot(map, slot);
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

static void vo_map_clear(VoValueMap *map) {
    if (map->constructing)
        vo_map_require_mutation(map, VO_EMBED_CONSTRUCTING);
    if (vo_map_iterating(map))
        vo_map_require_mutation(map, VO_EMBED_ITERATING);
    VoMapEntry **table = map->table;
    VoMapEntry **ordered = table ? table + map->capacity : NULL;
    size_t count = map->count;
    const VoMapType *type = map->type;
    map->table = NULL;
    map->count = map->used = map->capacity = 0;
    for (size_t i = 0; i < count; ++i) {
        VoObject *child = ordered[i]->owned;
        VoObject *key = ordered[i]->owned_key;
        if (child) vo_unlink(vo_allocation(child));
        if (key) vo_unlink(vo_allocation(key));
        type->drop(ordered[i]);
    }
    for (size_t i = 0; i < count; ++i) {
        VoObject *child = ordered[i]->owned;
        if (child)
            vo_invalidate_subtree(vo_allocation(child));
        VoObject *key = ordered[i]->owned_key;
        if (key)
            vo_invalidate_subtree(vo_allocation(key));
    }
    for (size_t i = 0; i < count; ++i) {
        VoObject *child = ordered[i]->owned;
        if (child)
            vo_reclaim_subtree(vo_allocation(child));
        VoObject *key = ordered[i]->owned_key;
        if (key)
            vo_reclaim_subtree(vo_allocation(key));
        free(ordered[i]);
    }
    free(table);
}

static VoEmbedStatus vo_set_add(VoValueMap *set, const void *key, VoMapEntry *entry, uint8_t *added) {
    VoEmbedStatus status = vo_map_put(set, key, entry, 1);
    *added = status == VO_EMBED_OK;
    return status == VO_EMBED_BOUNDS ? VO_EMBED_OK : status;
}

static VoEmbedStatus vo_set_add_weak(VoValueMap *set, VoMapEntry *staged, size_t offset,
                                     VoWeakControl **owned, uint8_t *added) {
    *added = 0;
    if (!vo_weak_target(*owned))
        return VO_EMBED_INVALID_WEAK;
    if (vo_map_at(set, owned))
        return VO_EMBED_OK;
    VoEmbedStatus status = vo_map_put_weak(set, owned, staged, 1, offset, owned);
    *added = status == VO_EMBED_OK;
    return status;
}

typedef enum { VO_SET_UNION, VO_SET_INTERSECTION, VO_SET_DIFFERENCE } VoSetOperation;

static const void *vo_set_key(const VoValueMap *set, const VoMapEntry *entry) {
    return (const unsigned char *)entry + set->type->key_offset;
}

static VoEmbedStatus vo_set_copy_matching(VoValueMap *result, const VoValueMap *source,
                                          const VoValueMap *other, int include, int filter, int observe) {
    for (size_t i = 0; i < source->count; ++i) {
        VoMapEntry *entry = vo_map_ordered(source)[i];
        if (filter && ((vo_map_at(other, vo_set_key(source, entry)) != NULL) != include))
            continue;
        VoEmbedStatus status = observe ?
            result->type->observe_set_object(result, *(VoObject * const *)vo_set_key(source, entry)) :
            result->type->copy_set_entry(result, entry);
        if (status != VO_EMBED_OK)
            return status;
    }
    return VO_EMBED_OK;
}

static VoEmbedStatus vo_set_combine_impl(const VoValueMap *left, const VoValueMap *right,
                                         VoValueMap *destination, VoSetOperation operation, int observe) {
    if (vo_map_iterating(destination))
        return VO_EMBED_ITERATING;
    VoOwner owner;
    VoValueMap *result = vo_map_new_owner(&owner, destination->type);
    VoEmbedStatus status = vo_set_copy_matching(result, left, right,
        operation == VO_SET_INTERSECTION, operation != VO_SET_UNION, observe);
    if (status == VO_EMBED_OK && operation == VO_SET_UNION)
        status = vo_set_copy_matching(result, right, left, 0, 1, observe);
    if (status == VO_EMBED_OK) {
        vo_map_release_entries(destination);
        destination->table = result->table;
        destination->count = result->count;
        destination->used = result->used;
        destination->capacity = result->capacity;
        destination->seed = result->seed;
        if (destination->type->rehome_set_entry)
            for (size_t i = 0; i < destination->count; ++i)
                destination->type->rehome_set_entry(destination, vo_map_ordered(destination)[i]);
        result->table = NULL;
        result->count = 0;
    }
    vo_release_owner();
    return status;
}

static VoEmbedStatus vo_set_combine(const VoValueMap *left, const VoValueMap *right,
                                    VoValueMap *destination, VoSetOperation operation) {
    return vo_set_combine_impl(left, right, destination, operation, 0);
}

static VoEmbedStatus vo_set_combine_embedded(const VoValueMap *left, const VoValueMap *right,
                                             VoValueMap *destination, VoSetOperation operation) {
    return vo_set_combine_impl(left, right, destination, operation, 1);
}

static void vo_map_end_iteration(VoObject *object, VoOwner *entry) {
    --((VoValueMap *)object)->active_iterators;
    vo_unlink_iterator(entry);
}

static void vo_map_begin_iteration(VoOwner *entry, VoWeakControl **slot, size_t *position) {
    VoValueMap *map = (VoValueMap *)vo_weak_target(*slot);
    vo_track_weak(entry, slot);
    if (map) {
        if (map->active_iterators == SIZE_MAX)
            vo_map_require(VO_EMBED_LIMIT);
        ++map->active_iterators;
        vo_link_iterator(&map->iterators, entry, position);
        entry->end_observation = vo_map_end_iteration;
    }
}
