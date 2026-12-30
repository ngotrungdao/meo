#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union AllocationHeader {
    size_t size;
    long double alignment;
    void *pointer_alignment;
} AllocationHeader;

static size_t live_blocks, live_bytes, allocation_attempts;

static void *counted_malloc(size_t size) {
    ++allocation_attempts;
    if (size > SIZE_MAX - sizeof(AllocationHeader))
        return NULL;
    AllocationHeader *header = malloc(sizeof(*header) + size);
    if (!header)
        return NULL;
    header->size = size;
    ++live_blocks;
    live_bytes += size;
    return header + 1;
}

static void *counted_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count)
        return NULL;
    size_t bytes = count * size;
    void *result = counted_malloc(bytes);
    if (result)
        memset(result, 0, bytes);
    return result;
}

static void counted_free(void *pointer) {
    if (!pointer)
        return;
    AllocationHeader *header = (AllocationHeader *)pointer - 1;
    if (!live_blocks || live_bytes < header->size)
        abort();
    --live_blocks;
    live_bytes -= header->size;
    free(header);
}

#define malloc counted_malloc
#define calloc counted_calloc
#define free counted_free
#define main sample_main
#include "program.c"
#undef main

static unsigned released_values;

static void release_value(MeoObject *object) {
    (void)object;
    ++released_values;
}

#ifdef EMBEDDED_IDENTITY_STRESS
#include "embedded_identity_stress_probe.h"
int main(void) {
    return probe_embedded_identity_stress();
}
#elif defined(LANGUAGE_CASCADE_PROBE)
int main(void) {
    int status = sample_main();
    return status || live_blocks || live_bytes || meo_owners != NULL;
}
#else
int main(void) {
    enum { DEPTH = 12000 };
    static const MeoTypeInfo target_type = {sizeof(MeoObject)};
    static const MeoTypeInfo value_type = {sizeof(MeoObject), release_value};
    MeoOwner map_owner, root_owner;
    MeoValueMap *map = meo_map_new_owner(&map_owner, &meo_map_type_1);
    size_t empty_bytes = 0;
    for (unsigned round = 0; round < 2; ++round) {
        MeoObject *key = meo_new_owner(&root_owner, &target_type);
        for (unsigned i = 0; i < DEPTH; ++i) {
            MeoObject *value = meo_allocate_object(&value_type);
            if (!value) return 1;
            meo_map_entry_1 staged = {0};
            staged.key = meo_weak_from_owner(key);
            staged.header.owned = value;
            MeoWeakControl *weak = staged.key;
            if (meo_map_put_weak_key(map, &staged.header, 1, offsetof(meo_map_entry_1, weak_entry), &weak))
                return 2;
            meo_link_child(&map->header, value);
            key = value;
        }
        size_t attempts = allocation_attempts;
        meo_release_owner();
        if (allocation_attempts != attempts || map->count || released_values != (round + 1) * DEPTH ||
            live_blocks != 2 || meo_pending_expirations)
            return 3;
        if (!round) empty_bytes = live_bytes;
        if (live_bytes != empty_bytes)
            return 4;
    }
    meo_release_owner();
    return live_blocks || live_bytes || meo_owners != NULL;
}
#endif
