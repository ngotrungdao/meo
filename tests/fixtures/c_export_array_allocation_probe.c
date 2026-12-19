#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static size_t live_allocations, allocation_attempts, fail_at, failed_at;
static void *probe_malloc(size_t size) {
    ++allocation_attempts;
    if (allocation_attempts == fail_at) {
        failed_at = allocation_attempts;
        return NULL;
    }
    void *result = malloc(size);
    if (result) ++live_allocations;
    return result;
}
static void *probe_calloc(size_t count, size_t size) {
    ++allocation_attempts;
    if (allocation_attempts == fail_at) {
        failed_at = allocation_attempts;
        return NULL;
    }
    void *result = calloc(count, size);
    if (result) ++live_allocations;
    return result;
}
static void probe_free(void *pointer) {
    if (pointer) {
        if (!live_allocations) abort();
        --live_allocations;
    }
    free(pointer);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define VO4_LIBRARY_RUNTIME
#define VO4_RUNTIME_VALIDATE
#include "generated.c"

static int token_exhaustion(void) {
    VoLibraryContext *context = NULL;
    vo4_p13_structexports_array_int32 first = {0}, partial = {0}, failed = {0};
    vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 nested = {0};
    int32_t result = 1234;
    if (vo4_p13_structexports_context_create(&context)) return 1;
    vo_library_array_token = UINT64_MAX - 2;
    if (vo4_p13_structexports_create_empty_array(context, &first) ||
        first._token != UINT64_MAX - 1 ||
        vo4_p13_structexports_create_output_pair(context, &partial, &nested, &result) !=
            VO4_LIBRARY_FAILED ||
        result != 1234 || partial.data || partial.length || partial.element_size || partial._token ||
        nested.data || nested.length || nested.element_size || nested._token ||
        vo4_p13_structexports_create_empty_array(context, &failed) != VO4_LIBRARY_FAILED ||
        failed.data || failed.length || failed.element_size || failed._token ||
        vo4_p13_structexports_context_destroy(context) != VO4_LIBRARY_BUSY ||
        vo4_p13_structexports_array_release_int32(context, &first) ||
        vo4_p13_structexports_context_destroy(context) || live_allocations)
        return 2;
    context = NULL;
    if (vo4_p13_structexports_context_create(&context) ||
        vo4_p13_structexports_create_empty_array(context, &failed) != VO4_LIBRARY_FAILED ||
        vo4_p13_structexports_context_destroy(context) || live_allocations)
        return 3;
    return 0;
}

int main(void) {
    for (size_t failure = 1; failure < 512; ++failure) {
        VoLibraryContext *context = NULL;
        fail_at = 0;
        if (vo4_p13_structexports_context_create(&context) != VO4_LIBRARY_OK) return 1;
        allocation_attempts = failed_at = 0;
        fail_at = failure;
        vo4_p13_structexports_array_int8 a_i8 = {0};
        vo4_p13_structexports_array_int16 a_i16 = {0};
        vo4_p13_structexports_array_int32 a_i32 = {0};
        vo4_p13_structexports_array_int64 a_i64 = {0};
        vo4_p13_structexports_array_uint8 a_u8 = {0};
        vo4_p13_structexports_array_uint16 a_u16 = {0};
        vo4_p13_structexports_array_uint32 a_u32 = {0};
        vo4_p13_structexports_array_uint64 a_u64 = {0};
        vo4_p13_structexports_array_float32 a_f32 = {0};
        vo4_p13_structexports_array_float64 a_f64 = {0};
        vo4_p13_structexports_array_bool a_bool = {0};
        vo4_p13_structexports_array_char4 a_char4 = {0};
        vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 a_nested = {0};
        int32_t result = 1234;
        int status = vo4_p13_structexports_create_value_arrays(context,
                &a_i8, &a_i16, &a_i32, &a_i64, &a_u8, &a_u16, &a_u32,
                &a_u64, &a_f32, &a_f64, &a_bool, &a_char4, &a_nested, &result);
        size_t attempts = allocation_attempts;
        fail_at = 0;
        if (status == VO4_LIBRARY_OK) {
            if (result != 13 ||
                vo4_p13_structexports_array_release_int8(context, &a_i8) ||
                vo4_p13_structexports_array_release_int16(context, &a_i16) ||
                vo4_p13_structexports_array_release_int32(context, &a_i32) ||
                vo4_p13_structexports_array_release_int64(context, &a_i64) ||
                vo4_p13_structexports_array_release_uint8(context, &a_u8) ||
                vo4_p13_structexports_array_release_uint16(context, &a_u16) ||
                vo4_p13_structexports_array_release_uint32(context, &a_u32) ||
                vo4_p13_structexports_array_release_uint64(context, &a_u64) ||
                vo4_p13_structexports_array_release_float32(context, &a_f32) ||
                vo4_p13_structexports_array_release_float64(context, &a_f64) ||
                vo4_p13_structexports_array_release_bool(context, &a_bool) ||
                vo4_p13_structexports_array_release_char4(context, &a_char4) ||
                vo4_p13_structexports_array_release_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564(context, &a_nested))
                return 2;
        } else if ((status != VO4_LIBRARY_FAILED && status != VO4_LIBRARY_FATAL) ||
                   result != 1234 || a_i8._token || a_i16._token || a_i32._token ||
                   a_i64._token || a_u8._token || a_u16._token || a_u32._token ||
                   a_u64._token || a_f32._token || a_f64._token || a_bool._token ||
                   a_char4._token || a_nested._token || failed_at != failure ||
                   attempts < failure) {
            return 3;
        }
        if (vo4_p13_structexports_context_destroy(context) != VO4_LIBRARY_OK ||
            live_allocations != 0)
            return 4;
        if (status == VO4_LIBRARY_OK) {
            if (attempts >= failure) return 5;
            if (token_exhaustion()) return 7;
            puts("PASS typed array result allocation-failure sweep");
            return 0;
        }
    }
    return 6;
}
