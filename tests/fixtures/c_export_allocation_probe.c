#include <stddef.h>
#include <stdlib.h>

static size_t live, attempts, fail_at;

static void *test_malloc(size_t size) {
    if (++attempts == fail_at) return NULL;
    void *result = malloc(size);
    if (result) ++live;
    return result;
}

static void *test_calloc(size_t count, size_t size) {
    if (++attempts == fail_at) return NULL;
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

int main(void) {
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 1;
        attempts = 0;
        fail_at = failure;
        VoLibraryBuffer buffer = {(unsigned char *)1, 123};
        int status = vo4_p7_exports_greet(context, (const unsigned char *)"Vo4", 3, &buffer);
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&buffer)) return 2;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   buffer.data != (unsigned char *)1 || buffer.length != 123) {
            return 3;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 4;
        if (status == VO4_LIBRARY_OK) break;
        if (failure == 31) return 5;
    }
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 6;
        attempts = 0;
        fail_at = failure;
        VoLibraryBuffer first = {(unsigned char *)1, 123}, second = {(unsigned char *)2, 456};
        int status = vo4_p7_exports_two_buffers(context, NULL, 0, &first, NULL, 0, &second);
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&first) || vo4_p7_exports_buffer_release(&second)) return 7;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   first.data != (unsigned char *)1 || first.length != 123 ||
                   second.data != (unsigned char *)2 || second.length != 456) {
            return 8;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 9;
        if (status == VO4_LIBRARY_OK) break;
        if (failure == 31) return 10;
    }
    for (size_t failure = 1; failure < 32; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p7_exports_context_create(&context)) return 11;
        attempts = 0;
        fail_at = failure;
        VoLibraryBuffer bytes = {(unsigned char *)1, 123}, text = {(unsigned char *)2, 456};
        int status = vo4_p7_exports_label_buffer(context, NULL, 0, &bytes, &text);
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (vo4_p7_exports_buffer_release(&bytes) || vo4_p7_exports_buffer_release(&text)) return 12;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   bytes.data != (unsigned char *)1 || bytes.length != 123 ||
                   text.data != (unsigned char *)2 || text.length != 456) {
            return 13;
        }
        if (vo4_p7_exports_context_destroy(context) || live) return 14;
        if (status == VO4_LIBRARY_OK) return 0;
    }
    return 15;
}
