#ifndef MEO_OWNERSHIP_SNAPSHOT_H
#define MEO_OWNERSHIP_SNAPSHOT_H
#include <stdint.h>
#include <stddef.h>

#include <stdlib.h>
#include <string.h>

/* Wire exports are always 196 words. Large registries are packed by the
   adapter into an exact-sized private table, never trusted from the wire. */
enum { MEO_SNAPSHOT_WORDS = 196, MEO_DESCRIPTOR_WORDS = 15,
       MEO_INLINE = 0x4d454f01,
       MEO_REGISTRY = 0x4d454f03, MEO_PACKED = 0x4d454f04 };

static int address_order(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static size_t control_start(const uint64_t *words) {
    return words[0] == MEO_INLINE ? 132 : 4 + 4 * words[1];
}

static const uint64_t *object_row(const uint64_t *words, uint64_t address) {
    if (!words || !address || (words[0] != MEO_INLINE && words[0] != MEO_PACKED)) return NULL;
    return bsearch(&address, words+4, words[1], 4*sizeof(uint64_t), address_order);
}

static const uint64_t *weak_row(const uint64_t *words, uint64_t control, int *expired) {
    if (!words || !control || (words[0] != MEO_INLINE && words[0] != MEO_PACKED)) return NULL;
    const uint64_t *entry = bsearch(&control, words+control_start(words), words[2],
                                    2*sizeof(uint64_t), address_order);
    if (!entry) return NULL;
    if (!entry[1]) *expired = 1;
    const uint64_t *row = object_row(words, entry[1]);
    return row && row[2] == control ? row : NULL;
}

/* Sort once per pause. Check both directions and walk each parent edge
   at most twice, without recursion even for deeply embedded trees. */
static int valid_snapshot(uint64_t *words) {
    if (words[0] != MEO_PACKED && (words[0] != MEO_INLINE || words[1] > 32 || words[2] > 32))
        return 0;
    size_t n = words[1], m = words[2];
    uint64_t *objects = words+4, *controls = words+control_start(words);
    qsort(objects, n, 4*sizeof(uint64_t), address_order);
    qsort(controls, m, 2*sizeof(uint64_t), address_order);
    uint64_t *ids = calloc(n ? n : 1, sizeof(*ids));
    if (!ids) return 0;
    int ok = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint64_t *row = objects+4*i;
        int expired = 0;
        ids[i] = row[3];
        if (!row[0] || !row[3] || (i && row[-4] == row[0]) ||
            (row[2] && weak_row(words, row[2], &expired) != row)) goto done;
    }
    for (size_t i = 0; i < m; ++i) {
        uint64_t control = controls[2*i];
        int expired = 0;
        if (!control || (i && controls[2*i-2] == control) ||
            (!weak_row(words, control, &expired) && !expired)) goto done;
    }
    qsort(ids, n, sizeof(*ids), address_order);
    for (size_t i = 1; i < n; ++i)
        if (ids[i] == ids[i-1]) goto done;
    for (size_t i = 0; i < n; ++i) ids[i] = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint64_t *row = objects+4*i;
        while (row) {
            size_t index = (row-objects)/4;
            if (ids[index] == i+1) goto done;
            if (ids[index]) break;
            ids[index] = i+1;
            if (!row[1]) break;
            row = object_row(words, row[1]);
            if (!row) goto done;
        }
    }
    ok = 1;
done:
    free(ids);
    return ok;
}
typedef struct {
    uint64_t *rows;
    uint64_t layout[MEO_DESCRIPTOR_WORDS], address, previous;
    size_t record, bytes;
} RegistryRead;

/* A descriptor authorizes only registry reads. It cannot be used as
   evidence of ownership or expiry until valid_snapshot succeeds. */
static int registry_layout(const uint64_t *h) {
    return !(h[0] != MEO_REGISTRY || (h[1] <= 32 && h[2] <= 32) ||
            h[6] < 2 || h[6] > 32 || h[7] >= h[6] || h[8] >= h[6] ||
            h[11] >= h[6] || h[9] > 32 || h[10] >= h[9] ||
            h[12] > 8*h[6]-4 || h[13] > 8*h[9]-4 || h[14] > 8*h[9]-4 ||
            !!h[1] != !!h[4] || !!h[2] != !!h[5] ||
            h[1] > (SIZE_MAX/8-4)/4 || h[2] > (SIZE_MAX/8-4-4*h[1])/2);
}

/* Short-lived, adapter-only windows. Crossing a window boundary requires
   an exact record read. Never assemble a row from a partial response. */
enum { OWNER_WINDOW = 1024, OWNER_SLOTS = 4 };
typedef struct {
    uint64_t base[OWNER_SLOTS];
    uint64_t data[OWNER_SLOTS][OWNER_WINDOW/sizeof(uint64_t)];
    unsigned next;
} OwnerCache;

static uint64_t registry_window(const RegistryRead *r) {
    uint64_t base = r->address & ~(uint64_t)(OWNER_WINDOW-1);
    if (r->bytes > OWNER_WINDOW || r->address-base > OWNER_WINDOW-r->bytes ||
        base > UINT64_MAX-OWNER_WINDOW) return 0;
    return base;
}

static const uint64_t *cached_record(const OwnerCache *cache, const RegistryRead *r) {
    uint64_t base = registry_window(r);
    if (base && cache)
        for (unsigned i = 0; i < OWNER_SLOTS; ++i)
            if (cache->base[i] == base)
                return cache->data[i]+(r->address-base)/sizeof(uint64_t);
    return NULL;
}

static void cache_window(OwnerCache *cache, uint64_t base, const unsigned char *bytes) {
    unsigned slot = cache->next;
    memcpy(cache->data[slot], bytes, OWNER_WINDOW);
    cache->base[slot] = base;
    cache->next = (slot+1)%OWNER_SLOTS;
}

/* Read validation registry links only, never addresses obtained from a
   parent, weak target or source expression. The header supplies native
   offsets so alignment differences between hosts do not affect decoding. */
static int registry_record(RegistryRead *p, const uint64_t *record) {
    uint64_t *h = p->layout;
    if (!p->rows) {
        memcpy(h, record, sizeof(p->layout));
        if (!registry_layout(h)) return 0;
        p->rows = calloc(4+4*h[1]+2*h[2], sizeof(uint64_t));
        if (!p->rows) return 0;
        memcpy(p->rows, h, 4*sizeof(uint64_t));
        p->rows[0] = MEO_PACKED;
        p->address = h[1] ? h[4] : h[5];
    } else {
        int object = p->record < h[1];
        if (record[object ? h[11] : h[10]] != p->previous) return 0;
        uint32_t busy, references;
        memcpy(&busy, (const char *)record+h[object ? 12 : 13], sizeof(busy));
        if (busy) return 0;
        if (object) {
            uint64_t *row = p->rows+4+4*p->record;
            if (record[0] > UINT64_MAX-8*h[6]) return 0;
            row[0] = p->address+8*h[6];
            row[1] = record[0] ? record[0]+8*h[6] : 0;
            row[2] = record[h[6]+1];
            row[3] = record[h[8]];
        } else {
            memcpy(&references, (const char *)record+h[14], sizeof(references));
            if (!references) return 0;
            uint64_t *row = p->rows+4+4*h[1]+2*(p->record-h[1]);
            row[0] = p->address;
            row[1] = record[0];
        }
        p->previous = p->address;
        p->address = record[object ? h[7] : h[9]];
        ++p->record;
        if (p->record == h[1] || p->record == h[1]+h[2]) {
            if (p->address) return 0;
            if (p->record == h[1]+h[2]) return 2;
            p->address = h[5];
            p->previous = 0;
        }
    }
    p->bytes = 8*(p->record < h[1] ? h[6]+2 : h[9]+1);
    return p->address && !(p->address & 7) && p->address <= UINT64_MAX-p->bytes;
}

#endif
