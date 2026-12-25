#ifndef MEO_TEST_PACKAGE_ALLOCATIONS_H
#define MEO_TEST_PACKAGE_ALLOCATIONS_H
#include <stdio.h>
#include <stdlib.h>

static void **blocks;
static size_t capacity;
static int live, calls, fail_at, invalid_free;

static void *tracked_realloc(void *ptr, size_t size) {
    int index = -1;
    if (ptr) {
        for (int i = live - 1; i >= 0; --i)
            if (blocks[i] == ptr) {
                index = i;
                break;
            }
        if (index < 0) {
            invalid_free = 1;
            return NULL;
        }
    }
    if (++calls == fail_at)
        return NULL;
    void *result = realloc(ptr, size);
    if (result) {
        if (index < 0) {
            if ((size_t)live == capacity) {
                capacity = capacity ? capacity * 2 : 256;
                void **grown = realloc(blocks, capacity * sizeof(*blocks));
                if (!grown) {
                    fputs("cannot grow test allocation ledger\n", stderr);
                    abort();
                }
                blocks = grown;
            }
            index = live++;
        }
        blocks[index] = result;
    }
    return result;
}

static void tracked_free(void *ptr) {
    if (!ptr)
        return;
    for (int i = live - 1; i >= 0; --i) {
        if (blocks[i] == ptr) {
            blocks[i] = blocks[--live];
            free(ptr);
            if (!live) {
                free(blocks);
                blocks = NULL;
                capacity = 0;
            }
            return;
        }
    }
    invalid_free = 1;
}

#endif
