#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void *live[2];
static int attempts, allocations, frees, fail_at, releases, calls;
static void *buffer_live;
static int buffer_attempts, buffer_frees;
static int inject_kind;
static void *array_live[2];
static int array_attempts, array_frees;
static void *buffer_malloc(size_t size) {
    if (++buffer_attempts == fail_at - 3) return NULL;
    if (buffer_live) abort();
    buffer_live = malloc(size);
    return buffer_live;
}
static void buffer_free(void *p) {
    if (!p) return;
    if (p != buffer_live) abort();
    buffer_live = NULL;
    ++buffer_frees;
    free(p);
}
static void *array_malloc(size_t size) {
    ++array_attempts;
    if ((fail_at == 9 && array_attempts == 1) ||
        (fail_at == 10 && array_attempts == 2))
        return NULL;
    for (int i = 0; i < 2; ++i)
        if (!array_live[i]) {
            array_live[i] = malloc(size);
            return array_live[i];
        }
    abort();
}
static void array_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 2; ++i)
        if (array_live[i] == p) {
            array_live[i] = NULL;
            ++array_frees;
            free(p);
            return;
        }
    abort();
}
static void *direct_malloc(size_t size) {
    if (fail_at == 3 || fail_at == 8) return NULL;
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
#define MEO_LIBRARY_RUNTIME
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
    MeoLibraryContext *context = NULL;
    uint32_t result = UINT32_C(0x12345678);
    meo_t7374616765_m7374616765_s426f78 box = {42};
    int64_t value = 99;
    if (argc != 2) return 1;
    fail_at = atoi(argv[1]);
    if (fail_at == 11) {
        meo_t7374616765_m7374616765_s4f75746572 input[] = {{{65}}};
        unsigned char a = 1, sentinel = 3;
        MeoLibraryBuffer out = {&sentinel, 13};
        int32_t result = 55;
        inject_kind = 3;
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_update_outer_array(context, input, 1, &a, 1, &out, &result) != MEO_LIBRARY_FAILED ||
            input[0].innerValue.chValue != 65 || a != 1 || out.data != &sentinel ||
            out.length != 13 || result != 55 || array_live[0] || array_live[1] ||
            buffer_live || meo_p5_stage_value(context, &value) != MEO_LIBRARY_OK || value != 42 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 11;
        return 0;
    }
    if (fail_at == 8) {
        int32_t input[] = {7, 8}, result = 55;
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_update_array(context, input, 2, &result) != MEO_LIBRARY_FATAL ||
            input[0] != 7 || input[1] != 8 || result != 55 ||
            array_attempts || array_frees || array_live[0] || array_live[1] ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_FAILED || value != 99 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 8;
        return 0;
    }
    if (fail_at == 9) {
        int32_t input[] = {7}, result = 55;
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_update_array(context, input, 1, &result) != MEO_LIBRARY_FAILED ||
            input[0] != 7 || result != 55 || array_attempts != 1 || array_frees ||
            array_live[0] || array_live[1] ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_OK || value != 42 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 9;
        return 0;
    }
    if (fail_at == 10) {
        int32_t left[] = {7}, right[] = {9}, result = 55;
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_update_two_arrays(context, left, 1, right, 1, &result) !=
                MEO_LIBRARY_FAILED ||
            left[0] != 7 || right[0] != 9 || result != 55 ||
            array_attempts != 2 || array_frees != 1 ||
            array_live[0] || array_live[1] ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_OK || value != 42 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 10;
        return 0;
    }
    if (fail_at == 6 || fail_at == 7) {
        meo_t7374616765_m7374616765_s4f75746572 outer = {{65}}, result_outer = {{66}};
        unsigned char a = 1, sentinel = 3;
        MeoLibraryBuffer out = {&sentinel, 13};
        inject_kind = fail_at - 5;
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_nested(context, &outer, &a, 1, &out, &result_outer) != MEO_LIBRARY_FAILED ||
            outer.innerValue.chValue != 65 || result_outer.innerValue.chValue != 66 ||
            a != 1 || out.data != &sentinel || out.length != 13 ||
            buffer_attempts != 1 || buffer_frees != 1 || buffer_live ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_OK || value != 42 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 7;
        return 0;
    }
    if (fail_at == 4 || fail_at == 5) {
        unsigned char a = 1, b = 2, sentinel_a = 3, sentinel_b = 4;
        MeoLibraryBuffer out_a = {&sentinel_a, 13}, out_b = {&sentinel_b, 14};
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_combined(context, &box, &a, 1, &out_a, &b, 1, &out_b) != MEO_LIBRARY_FAILED ||
            box.valueData != 42 || a != 1 || b != 2 ||
            out_a.data != &sentinel_a || out_a.length != 13 ||
            out_b.data != &sentinel_b || out_b.length != 14 ||
            buffer_attempts != fail_at - 3 || buffer_frees != fail_at - 4 || buffer_live ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_OK || value != 42 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK) return 6;
        return 0;
    }
    if (fail_at == 3) {
        if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
            meo_p5_stage_direct(context, &value) != MEO_LIBRARY_FATAL ||
            value != 99 || calls || releases != 1 ||
            meo_p5_stage_value(context, &value) != MEO_LIBRARY_FAILED || value != 99 ||
            meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK || releases != 1) return 5;
        return 0;
    }
    if (meo_p5_stage_context_create(&context) != MEO_LIBRARY_OK ||
        meo_p5_stage_exercise(context, &box, &result) != MEO_LIBRARY_FATAL ||
        result != UINT32_C(0x12345678) || box.valueData != 42) return 2;
    int expected_attempts = fail_at ? fail_at : 2;
    int expected_allocations = fail_at ? fail_at - 1 : 2;
    if (attempts != expected_attempts || allocations != expected_allocations ||
        frees != expected_allocations || live[0] || live[1] ||
        releases != 1 || calls != (fail_at == 0)) return 3;
    if (meo_p5_stage_value(context, &value) != MEO_LIBRARY_FAILED || value != 99 ||
        meo_p5_stage_context_destroy(context) != MEO_LIBRARY_OK ||
        frees != expected_allocations || releases != 1) return 4;
    return 0;
}
