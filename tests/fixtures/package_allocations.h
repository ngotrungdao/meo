#ifndef VO4_TEST_PACKAGE_ALLOCATIONS_H
#define VO4_TEST_PACKAGE_ALLOCATIONS_H
#include <stdio.h>
#include <stdlib.h>

static void *blocks[4096];
static int live, calls, fail_at, invalid_free;

static void *tracked_realloc(void *ptr, size_t size) {
    int index = -1;
    if (ptr) {
        for (int i = 0; i < live; i++)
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
            if (live == (int)(sizeof(blocks) / sizeof(*blocks))) {
                fprintf(stderr, "allocation tracker capacity exceeded\n");
                exit(1);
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
    for (int i = 0; i < live; i++) {
        if (blocks[i] == ptr) {
            blocks[i] = blocks[--live];
            free(ptr);
            return;
        }
    }
    invalid_free = 1;
}

#endif
