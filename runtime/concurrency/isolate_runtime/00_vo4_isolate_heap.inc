#include <stdint.h>
#include <stdlib.h>
#ifndef VO4_ISOLATE_HEAP_BYTES
#define VO4_ISOLATE_HEAP_BYTES SIZE_MAX
#endif
#ifndef VO4_PROCESS_HEAP_BYTES
#define VO4_PROCESS_HEAP_BYTES SIZE_MAX
#endif
typedef struct { size_t bytes; } VoHeap;
typedef union {
    struct { VoHeap *heap; size_t bytes; } charge;
    long double alignment;
} VoCharge;
static VoHeap vo_main_heap, vo_process_heap;
static __thread VoHeap *vo_heap = &vo_main_heap;
static int vo_heap_reserve(VoHeap *heap, size_t limit, size_t bytes) {
    size_t old = __atomic_load_n(&heap->bytes, __ATOMIC_RELAXED);
    do {
        if (bytes > limit - old) return 0;
    } while (!__atomic_compare_exchange_n(&heap->bytes, &old, old + bytes, 0,
                                          __ATOMIC_RELAXED, __ATOMIC_RELAXED));
    return 1;
}
static void vo_heap_refund(VoHeap *heap, size_t bytes) {
    if (__atomic_fetch_sub(&heap->bytes, bytes, __ATOMIC_RELAXED) < bytes) abort();
}
static void *vo_heap_allocate(size_t bytes, int clear) {
    if (bytes > SIZE_MAX - sizeof(VoCharge)) return NULL;
    bytes += sizeof(VoCharge);
    if (!vo_heap_reserve(vo_heap, VO4_ISOLATE_HEAP_BYTES, bytes)) return NULL;
    if (vo_heap_reserve(&vo_process_heap, VO4_PROCESS_HEAP_BYTES, bytes)) {
        VoCharge *entry = clear ? calloc(1, bytes) : malloc(bytes);
        if (entry) {
            entry->charge.heap = vo_heap; entry->charge.bytes = bytes;
            return entry + 1;
        }
        vo_heap_refund(&vo_process_heap, bytes);
    }
    vo_heap_refund(vo_heap, bytes);
    return NULL;
}
static void *vo_heap_calloc(size_t n, size_t size) {
    return n && size > SIZE_MAX / n ? NULL : vo_heap_allocate(n * size, 1);
}
static void vo_heap_free(void *ptr) {
    if (!ptr) return;
    VoCharge *entry = (VoCharge *)ptr - 1;
    VoCharge saved = *entry;
    free(entry);
    vo_heap_refund(saved.charge.heap, saved.charge.bytes);
    vo_heap_refund(&vo_process_heap, saved.charge.bytes);
}
#pragma push_macro("malloc")
#pragma push_macro("calloc")
#pragma push_macro("free")
#undef malloc
#undef calloc
#undef free
#define malloc(bytes) vo_heap_allocate((bytes), 0)
#define calloc vo_heap_calloc
#define free vo_heap_free
