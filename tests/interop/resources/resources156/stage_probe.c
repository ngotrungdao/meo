/* Include the generated adapter unmodified, with a private staging ledger. */
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
static int fail_next = 1, pending;
static void *allocate_stage(size_t n, size_t size) {
    if (fail_next) { fail_next = 0; return NULL; }
    void *p = calloc(n, size);
    if (p) ++pending;
    return p;
}
static void dispose_stage(void *p) {
    if (!p || pending != 1) abort();
    --pending;
    free(p);
}
#define calloc allocate_stage
#define free dispose_stage
#include "bindings.c"
#undef free
#undef calloc

int main(void) {
    uint32_t src[2] = {42}, dst[2] = {99};
    int n = 41;
    if (meo_wrap_transform(src, 8, 0, 4, src, 8, 0, 4, &n, 0) != -2147483649LL ||
        meo_wrap_transform(src, 8, 4, 4, src + 1, 4, 0, 4, &n, 0) != -2147483649LL ||
        meo_wrap_transform(src, 8, 0, 4, dst, 8, 0, 4, &n, 0) != -2147483650LL ||
        calls() || pending || n != 41 || dst[0] != 99) abort();
    for (int mode = 1; mode <= 4; ++mode) {
        if (!meo_wrap_transform(src, 8, 0, 4, dst, 8, 0, 4, &n, mode) ||
            n != 41 || dst[0] != 99 || pending) abort();
    }
    if (meo_wrap_transform(src, 8, 0, 4, dst, 8, 0, 4, &n, 0) ||
        n != 4 || dst[0] != 42 || pending) abort();
    if (!registry_test() || !storage_test("hello")) abort();
    puts("balanced");
    return 0;
}
