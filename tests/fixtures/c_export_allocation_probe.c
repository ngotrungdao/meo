#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(VO4_ALLOCATION_CLIENT)
#include "generated.h"
typedef vo4_context VoLibraryContext;
typedef vo4_buffer VoLibraryBuffer;
#define VO4_LIBRARY_OK VO4_OK
#define VO4_LIBRARY_FAILED VO4_FAILED
#define VO4_LIBRARY_FATAL VO4_FATAL
size_t *vo4_test_live(void);
size_t *vo4_test_attempts(void);
size_t *vo4_test_fail_at(void);
size_t *vo4_test_failed_at(void);
size_t *vo4_test_injection_disabled(void);
#define live (*vo4_test_live())
#define attempts (*vo4_test_attempts())
#define fail_at (*vo4_test_fail_at())
#define failed_at (*vo4_test_failed_at())
#define injection_disabled (*vo4_test_injection_disabled())
#else
static size_t live, attempts, fail_at, failed_at, injection_disabled;

static int test_inject_failure(void) {
    ++attempts;
    if (attempts != fail_at || injection_disabled) return 0;
    /* Record only the branch that really makes the allocator return NULL. */
    failed_at = attempts;
    return 1;
}

static void *test_malloc(size_t size) {
    if (test_inject_failure()) return NULL;
    void *result = malloc(size);
    if (result) ++live;
    return result;
}

static void *test_calloc(size_t count, size_t size) {
    if (test_inject_failure()) return NULL;
    void *result = calloc(count, size);
    if (result) ++live;
    return result;
}

static void test_free(void *pointer) {
    if (pointer) {
        if (!live) abort();
        --live;
        free(pointer);
    }
}

#define malloc test_malloc
#define calloc test_calloc
#define free test_free
#define VO4_LIBRARY_RUNTIME
#include "library.c"

#ifdef VO4_ALLOCATION_LIBRARY
#ifdef _WIN32
#define TEST_EXPORT __declspec(dllexport)
#else
#define TEST_EXPORT __attribute__((visibility("default")))
#endif
TEST_EXPORT size_t *vo4_test_live(void) { return &live; }
TEST_EXPORT size_t *vo4_test_attempts(void) { return &attempts; }
TEST_EXPORT size_t *vo4_test_fail_at(void) { return &fail_at; }
TEST_EXPORT size_t *vo4_test_failed_at(void) { return &failed_at; }
TEST_EXPORT size_t *vo4_test_injection_disabled(void) { return &injection_disabled; }
/* Called only by an isolated sanitizer negative-control process. */
TEST_EXPORT int vo4_test_asan_fault(void) {
    volatile int *p = (volatile int *)malloc(sizeof(*p));
    if (!p) return 2;
    *p = 7;
    free((void *)p);
    return *p;
}
TEST_EXPORT int vo4_test_ubsan_fault(void) {
    volatile int value = 2147483647;
    return value + 1;
}
#endif
#endif

#ifndef VO4_ALLOCATION_LIBRARY
static int injection_matches(int status, size_t failure, size_t observed_attempts) {
    if (status == VO4_LIBRARY_OK) {
        /* Earlier iterations must have failed; this one must not reach fail_at. */
        return failure > 1 && !failed_at && observed_attempts < failure;
    }
    return failed_at == failure && observed_attempts >= failure;
}

int main(int argc, char **argv) {
    size_t disabled_sweep = 0;
    /* Child negative controls disable real NULL injection, not the ledger checks.
       Selecting later sweeps also proves earlier sweeps cannot satisfy them. */
    if (argc == 2 && !strcmp(argv[1], "--disable-injection=1")) disabled_sweep = 1;
    else if (argc == 2 && !strcmp(argv[1], "--disable-injection=2")) disabled_sweep = 2;
    else if (argc == 2 && !strcmp(argv[1], "--disable-injection=3")) disabled_sweep = 3;
    else if (argc != 1) return 19;
    injection_disabled = disabled_sweep == 1;
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 1;
        attempts = 0;
        failed_at = 0;
        fail_at = failure;
        VoLibraryBuffer buffer = {(unsigned char *)1, 123};
        int status = vo4_p7_exports_greet(context, (const unsigned char *)"Vo4", 3, &buffer);
        size_t observed_attempts = attempts;
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&buffer)) return 2;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   buffer.data != (unsigned char *)1 || buffer.length != 123) {
            return 3;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 4;
        if (!injection_matches(status, failure, observed_attempts)) {
            fputs("VO4 allocation ledger: missing injection in greet sweep\n", stderr);
            return 16;
        }
        if (status == VO4_LIBRARY_OK) break;
        if (failure == 31) return 5;
    }
    injection_disabled = disabled_sweep == 2;
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 6;
        attempts = 0;
        failed_at = 0;
        fail_at = failure;
        VoLibraryBuffer first = {(unsigned char *)1, 123}, second = {(unsigned char *)2, 456};
        int status = vo4_p7_exports_two_buffers(context, NULL, 0, &first, NULL, 0, &second);
        size_t observed_attempts = attempts;
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&first) || vo4_p7_exports_buffer_release(&second)) return 7;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   first.data != (unsigned char *)1 || first.length != 123 ||
                   second.data != (unsigned char *)2 || second.length != 456) {
            return 8;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 9;
        if (!injection_matches(status, failure, observed_attempts)) {
            fputs("VO4 allocation ledger: missing injection in two_buffers sweep\n", stderr);
            return 17;
        }
        if (status == VO4_LIBRARY_OK) break;
        if (failure == 31) return 10;
    }
    injection_disabled = disabled_sweep == 3;
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 11;
        attempts = 0;
        failed_at = 0;
        fail_at = failure;
        VoLibraryBuffer bytes = {(unsigned char *)1, 123}, text = {(unsigned char *)2, 456};
        int status = vo4_p7_exports_label_buffer(context, NULL, 0, &bytes, &text);
        size_t observed_attempts = attempts;
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&bytes) || vo4_p7_exports_buffer_release(&text)) return 12;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   bytes.data != (unsigned char *)1 || bytes.length != 123 ||
                   text.data != (unsigned char *)2 || text.length != 456) {
            return 13;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 14;
        if (!injection_matches(status, failure, observed_attempts)) {
            fputs("VO4 allocation ledger: missing injection in label_buffer sweep\n", stderr);
            return 18;
        }
        if (status == VO4_LIBRARY_OK) return 0;
    }
    return 15;
}
#endif
