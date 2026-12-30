/* Force both quota failures and a failed underlying realloc during handoff. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
static int refuse;
static void *resize(void *p, size_t n) { return refuse ? NULL : realloc(p, n); }
#define realloc resize
#define MEO_ISOLATE_HEAP_BYTES 128
#define MEO_PROCESS_HEAP_BYTES 160
#include "../../../../runtime/concurrency/isolate_runtime/00_meo_isolate_heap.inc"

int main(void) {
    MeoHeap receiver = {0};
    unsigned char *p = realloc(NULL, 16);
    assert(p);
    memset(p, 42, 16);
    size_t initial = sizeof(MeoCharge) + 16;
    assert(meo_main_heap.bytes == initial && meo_process_heap.bytes == initial);
    assert(!realloc(p, SIZE_MAX) && !realloc(p, 128));
    meo_heap = &receiver;
    refuse = 1;
    assert(!realloc(p, 32));
    refuse = 0;
    assert(!receiver.bytes && meo_main_heap.bytes == initial && meo_process_heap.bytes == initial);
    void *other = malloc(128 - sizeof(MeoCharge));
    assert(other && !realloc(p, 32));
    meo_heap = &meo_main_heap;
    assert(!realloc(p, 40)); /* process limit only */
    free(other);
    assert(!receiver.bytes && meo_main_heap.bytes == initial && meo_process_heap.bytes == initial);
    meo_heap = &receiver;
    p = realloc(p, 16);
    assert(p && !meo_main_heap.bytes && receiver.bytes == initial);
    p = realloc(p, 48);
    assert(p && p[15] == 42 && receiver.bytes == initial + 32);
    p = realloc(p, 8);
    assert(p && p[7] == 42 && receiver.bytes == initial - 8);
    assert(!realloc(p, 0));
    assert(!receiver.bytes && !meo_main_heap.bytes && !meo_process_heap.bytes);
    meo_heap = &meo_main_heap;
    return 0;
}
