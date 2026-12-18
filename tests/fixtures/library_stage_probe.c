#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void *live[2];
static int attempts, allocations, frees, fail_at, releases, calls;
static void *direct_malloc(size_t size) {
    if (fail_at == 3) return NULL;
    return malloc(size);
}
static void *stage_malloc(size_t size) {
    if (++attempts == fail_at) return NULL;
    void *p = malloc(size);
    if (!p || allocations >= 2) abort();
    live[allocations++] = p;
    return p;
}
static void stage_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 2; ++i) {
        if (live[i] == p) {
            live[i] = NULL;
            ++frees;
            free(p);
            return;
        }
    }
    abort();
}
#define VO4_LIBRARY_RUNTIME
#include "stage.c"

void *native_open(void) { static int resource; return &resource; }
void native_release(void *p) { if (!p) abort(); ++releases; }
uint32_t native_bad(int *a, int *b, const _Bool *c) {
    if (!a || !b || c || a == b) abort();
    ++calls;
    return UINT32_C(0x110000);
}
int64_t native_direct(const int32_t *a) { if (!a) abort(); ++calls; return 42; }

int main(int argc, char **argv) {
    VoLibraryContext *context = NULL;
    uint32_t result = UINT32_C(0x12345678);
    int64_t value = 99;
    if (argc != 2) return 1;
    fail_at = atoi(argv[1]);
    if (fail_at == 3) {
        if (vo4_p5_stage_context_create(&context) != VO4_LIBRARY_OK ||
            vo4_p5_stage_direct(context, &value) != VO4_LIBRARY_FATAL ||
            value != 99 || calls || releases != 1 ||
            vo4_p5_stage_value(context, &value) != VO4_LIBRARY_FAILED || value != 99 ||
            vo4_p5_stage_context_destroy(context) != VO4_LIBRARY_OK || releases != 1) return 5;
        return 0;
    }
    if (vo4_p5_stage_context_create(&context) != VO4_LIBRARY_OK ||
        vo4_p5_stage_exercise(context, &result) != VO4_LIBRARY_FATAL ||
        result != UINT32_C(0x12345678)) return 2;
    int expected_attempts = fail_at ? fail_at : 2;
    int expected_allocations = fail_at ? fail_at - 1 : 2;
    if (attempts != expected_attempts || allocations != expected_allocations ||
        frees != expected_allocations || live[0] || live[1] ||
        releases != 1 || calls != (fail_at == 0)) return 3;
    if (vo4_p5_stage_value(context, &value) != VO4_LIBRARY_FAILED || value != 99 ||
        vo4_p5_stage_context_destroy(context) != VO4_LIBRARY_OK ||
        frees != expected_allocations || releases != 1) return 4;
    return 0;
}
