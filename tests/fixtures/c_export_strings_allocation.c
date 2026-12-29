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

#ifdef MEO_STRING_ALLOCATION_LIBRARY
#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
int meo_string_allocation_sweep(void) {
#else
int main(void) {
#endif
    const unsigned char bytes[] = {'a', 0, 0xc3, 0xa9};
    MeoLibraryStringView input[] = {{bytes, sizeof bytes}, {bytes, sizeof bytes}, {NULL, 0}};
    for (size_t failure = 1; failure < 512; ++failure) {
        MeoLibraryContext *context = NULL;
        meo_p13_structexports_array_string a = {0}, b = {0};
        int64_t result = -1;
        fail_at = 0;
        if (meo_p13_structexports_context_create(&context)) return 1;
        attempts = failed_at = 0; fail_at = failure;
        int status = meo_p13_structexports_string_roundtrip(context, input, 3, &a, &b, &result);
        size_t used = attempts;
        fail_at = 0;
        if (!status) {
            if (result != 3 || a.length != 3 || b.length != 3 ||
                meo_p13_structexports_array_release_string(context, &a) ||
                meo_p13_structexports_array_release_string(context, &b)) return 2;
        } else if ((status != MEO_LIBRARY_FAILED && status != MEO_LIBRARY_FATAL) ||
                   result != -1 || a.data || a.length || a.element_size || a._token ||
                   b.data || b.length || b.element_size || b._token ||
                   failed_at != failure) return 3;
        if (meo_p13_structexports_context_destroy(context) || live) return 4;
        if (!status) {
            if (used >= failure) return 5;
            puts("PASS string array allocation-failure sweep");
            return 0;
        }
    }
    return 6;
}
