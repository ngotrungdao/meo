#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>

static size_t live, attempts, fail_at, failed_at;
static void *test_malloc(size_t n) {
    if (++attempts == fail_at) { failed_at = attempts; return NULL; }
    void *p = malloc(n); if (p) ++live; return p;
}
static void *test_calloc(size_t n, size_t s) {
    if (++attempts == fail_at) { failed_at = attempts; return NULL; }
    void *p = calloc(n, s); if (p) ++live; return p;
}
static void test_free(void *p) {
    if (p) { if (!live) abort(); --live; } free(p);
}
#define malloc test_malloc
#define calloc test_calloc
#define free test_free
#define MEO_LIBRARY_RUNTIME
#define MEO_RUNTIME_VALIDATE
#include "generated.c"
