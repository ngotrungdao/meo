#include <stdint.h>
#include <stdlib.h>
#ifndef MEO_ISOLATE_HEAP_BYTES
#define MEO_ISOLATE_HEAP_BYTES SIZE_MAX
#endif
#ifndef MEO_PROCESS_HEAP_BYTES
#define MEO_PROCESS_HEAP_BYTES SIZE_MAX
#endif
typedef struct { size_t bytes; } MeoHeap;
typedef union {
    struct { MeoHeap *heap; size_t bytes; } charge;
    long double alignment;
} MeoCharge;
static MeoHeap meo_main_heap, meo_process_heap;
static __thread MeoHeap *meo_heap = &meo_main_heap;
static int meo_heap_reserve(MeoHeap *heap, size_t limit, size_t bytes) {
    size_t old = __atomic_load_n(&heap->bytes, __ATOMIC_RELAXED);
    do {
        if (bytes > limit - old) return 0;
    } while (!__atomic_compare_exchange_n(&heap->bytes, &old, old + bytes, 0,
                                          __ATOMIC_RELAXED, __ATOMIC_RELAXED));
    return 1;
}
static void meo_heap_refund(MeoHeap *heap, size_t bytes) {
    if (__atomic_fetch_sub(&heap->bytes, bytes, __ATOMIC_RELAXED) < bytes) abort();
}
static void *meo_heap_allocate(size_t bytes, int clear) {
    if (bytes > SIZE_MAX - sizeof(MeoCharge)) return NULL;
    bytes += sizeof(MeoCharge);
    if (!meo_heap_reserve(meo_heap, MEO_ISOLATE_HEAP_BYTES, bytes)) return NULL;
    if (meo_heap_reserve(&meo_process_heap, MEO_PROCESS_HEAP_BYTES, bytes)) {
        MeoCharge *entry = clear ? calloc(1, bytes) : malloc(bytes);
        if (entry) {
            entry->charge.heap = meo_heap; entry->charge.bytes = bytes;
            return entry + 1;
        }
        meo_heap_refund(&meo_process_heap, bytes);
    }
    meo_heap_refund(meo_heap, bytes);
    return NULL;
}
static void *meo_heap_calloc(size_t n, size_t size) {
    return n && size > SIZE_MAX / n ? NULL : meo_heap_allocate(n * size, 1);
}
static void meo_heap_free(void *ptr) {
    if (!ptr) return;
    MeoCharge *entry = (MeoCharge *)ptr - 1;
    MeoCharge saved = *entry;
    free(entry);
    meo_heap_refund(saved.charge.heap, saved.charge.bytes);
    meo_heap_refund(&meo_process_heap, saved.charge.bytes);
}
#pragma push_macro("malloc")
#pragma push_macro("calloc")
#pragma push_macro("free")
#undef malloc
#undef calloc
#undef free
#define malloc(bytes) meo_heap_allocate((bytes), 0)
#define calloc meo_heap_calloc
#define free meo_heap_free
