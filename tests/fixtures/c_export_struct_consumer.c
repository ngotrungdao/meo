#include "structexports.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    float fraction;
    int32_t count;
    double total;
    vo4_bool enabled;
} ExpectedMixed;

_Static_assert(sizeof(ExpectedMixed) == sizeof(vo4_p13_structexports_struct_Mixed),
               "Mixed size mismatch");
_Static_assert(_Alignof(ExpectedMixed) == _Alignof(vo4_p13_structexports_struct_Mixed),
               "Mixed alignment mismatch");
_Static_assert(offsetof(ExpectedMixed, fraction) ==
               offsetof(vo4_p13_structexports_struct_Mixed, v_fraction), "fraction offset");
_Static_assert(offsetof(ExpectedMixed, count) ==
               offsetof(vo4_p13_structexports_struct_Mixed, v_count), "count offset");
_Static_assert(offsetof(ExpectedMixed, total) ==
               offsetof(vo4_p13_structexports_struct_Mixed, v_total), "total offset");
_Static_assert(offsetof(ExpectedMixed, enabled) ==
               offsetof(vo4_p13_structexports_struct_Mixed, v_enabled), "enabled offset");

int main(void) {
    vo4_context *context = NULL;
    vo4_p13_structexports_struct_Mixed input = {1.25f, 19, 8.5, 1};
    vo4_p13_structexports_struct_Mixed result = {0};
    vo4_p13_structexports_struct_Nested nested = {{2.0f, -4, 9.0, 0}, UINT32_C(0x1f642)};
    vo4_p13_structexports_struct_Nested nested_result = {0};
    if (vo4_p13_structexports_context_create(&context) != VO4_OK)
        return 1;
    if (vo4_p13_structexports_transform(context, input, &result) != VO4_OK ||
        result.v_fraction != 2.75f || result.v_count != 16 ||
        result.v_total != 17.0 || result.v_enabled != 0)
        return 2;
    if (vo4_p13_structexports_transform_nested(context, nested, &nested_result) != VO4_OK ||
        nested_result.v_value.v_fraction != 4.0f ||
        nested_result.v_value.v_count != 1 ||
        nested_result.v_value.v_total != 5.0 ||
        nested_result.v_value.v_enabled != 1 ||
        nested_result.v_marker != UINT32_C(0x1f642))
        return 3;
    if (vo4_p13_structexports_copy_pointer(context, &nested, &nested) != VO4_OK ||
        nested.v_value.v_count != -4 || nested.v_marker != UINT32_C(0x1f642) ||
        vo4_p13_structexports_copy_pointer(context, NULL, &nested_result) != VO4_INVALID_ARGUMENT ||
        nested_result.v_value.v_count != 1)
        return 5;
    if (vo4_p13_structexports_fail_pointer(context, &nested, &nested_result) != VO4_EXCEPTION ||
        nested_result.v_value.v_count != 1 ||
        vo4_p13_structexports_call_pointer(context, nested, &nested_result) != VO4_OK ||
        nested_result.v_value.v_count != -4)
        return 6;
    int32_t updated = 0;
    if (vo4_p13_structexports_update(context, &nested, &updated) != VO4_OK ||
        updated != 6 || nested.v_value.v_count != 7 ||
        vo4_p13_structexports_update_fail(context, &nested) != VO4_EXCEPTION ||
        nested.v_value.v_count != 7 ||
        vo4_p13_structexports_update(context, NULL, &updated) != VO4_INVALID_ARGUMENT ||
        updated != 6 ||
        vo4_p13_structexports_update_two(context, &nested, &nested) != VO4_INVALID_ARGUMENT ||
        nested.v_value.v_count != 7 ||
        vo4_p13_structexports_update(context, &nested, &nested.v_value.v_count) != VO4_INVALID_ARGUMENT ||
        nested.v_value.v_count != 7 ||
        vo4_p13_structexports_call_update(context, nested, &updated) != VO4_OK ||
        updated != 17 || nested.v_value.v_count != 7)
        return 7;
    nested_result = nested;
    if (vo4_p13_structexports_update_two(context, &nested, &nested_result) != VO4_OK ||
        nested.v_value.v_count != 8 || nested_result.v_value.v_count != 9)
        return 8;
    if (vo4_p13_structexports_update_buffer(context, &nested, NULL, 0,
            (vo4_buffer *)(void *)&nested) != VO4_INVALID_ARGUMENT ||
        nested.v_value.v_count != 8)
        return 9;
    vo4_buffer buffer = {0};
    unsigned char byte = 3;
    if (vo4_p13_structexports_update_buffer(context, &nested, &byte, 1, &buffer) != VO4_OK ||
        nested.v_value.v_count != 55 || byte != 3 || buffer.length != 1 ||
        buffer.data[0] != 9 || vo4_p13_structexports_buffer_release(&buffer) != VO4_OK)
        return 10;
    /* A byte input may partially overlap a mutable struct output. It is
       snapshotted before either result is published. */
    unsigned char before[sizeof nested];
    memcpy(before, &nested, sizeof nested);
    if (vo4_p13_structexports_update_buffer(context, &nested,
            (const unsigned char *)&nested + 1, sizeof nested - 1, &buffer) != VO4_OK ||
        buffer.length != sizeof nested - 1 || buffer.data[0] != 9 ||
        memcmp(buffer.data + 1, before + 2, sizeof nested - 2) ||
        vo4_p13_structexports_buffer_release(&buffer) != VO4_OK)
        return 11;
    int32_t values[] = {2, -3, 5};
    int32_t array_result = -1;
    int64_t total = -1;
    vo4_bool array_is_null = 0;
    if (vo4_p13_structexports_sum_array(context, values, 3, &total) != VO4_OK ||
        total != 4 || values[0] != 2 ||
        vo4_p13_structexports_update_array(context, values, 3, &array_result) != VO4_OK ||
        array_result != 3 || values[0] != 5 || values[1] != 0 || values[2] != 8 ||
        vo4_p13_structexports_fail_array(context, values, 3, &array_result) != VO4_EXCEPTION ||
        array_result != 3 ||
        values[0] != 5 || values[1] != 0 || values[2] != 8 ||
        vo4_p13_structexports_update_array(context, NULL, 0, &array_result) != VO4_OK ||
        array_result != 0 ||
        vo4_p13_structexports_sum_array(context, NULL, 0, &total) != VO4_OK || total != 0 ||
        vo4_p13_structexports_array_is_null(context, NULL, 0, &array_is_null) != VO4_OK ||
        !array_is_null ||
        vo4_p13_structexports_array_is_null(context, values, 0, &array_is_null) != VO4_OK ||
        array_is_null ||
        vo4_p13_structexports_sum_array(context, NULL, 1, &total) != VO4_INVALID_ARGUMENT ||
        total != 0 ||
        vo4_p13_structexports_sum_array(context, values, (size_t)INT64_MAX + 1, &total) !=
            VO4_INVALID_ARGUMENT || total != 0)
        return 12;
    int32_t other[] = {7, 11};
    vo4_status array_status = vo4_p13_structexports_update_two_arrays(context, values, 3,
        other, 2, &array_result);
    if (array_status != VO4_OK) return 20 + array_status;
    if (values[0] != 6 || other[0] != 9 || array_result != 3) return 30;
    if (
        vo4_p13_structexports_update_two_arrays(context, values, 3, values + 1, 2,
            &array_result) != VO4_INVALID_ARGUMENT || values[0] != 6 || values[1] != 0)
        return 15;
    if (
        vo4_p13_structexports_update_array(context, values, 3, values) !=
            VO4_INVALID_ARGUMENT || values[0] != 6)
        return 16;
    if (
        vo4_p13_structexports_resize_array(context, values, 3, &array_result) !=
            VO4_FAILED || array_result != 3 || values[0] != 6 || values[1] != 0)
        return 17;
    array_status = vo4_p13_structexports_update_array_and_struct(context,
        (int32_t *)&nested, 3, &nested, &array_result);
    if (array_status != VO4_INVALID_ARGUMENT) return 40 + array_status;
    if (nested.v_value.v_count != 55) return 50;
    int32_t before_array_buffer_overlap[] = {values[0], values[1], values[2]};
    array_status = vo4_p13_structexports_update_array_and_buffer(context, values, 3,
        NULL, 0, (vo4_buffer *)(void *)values, &array_result);
    if (array_status != VO4_INVALID_ARGUMENT ||
        memcmp(values, before_array_buffer_overlap, sizeof values) != 0)
        return 51;
    vo4_p13_structexports_struct_Nested nested_values[] = {
        {{1.0f, 4, 2.0, 0}, UINT32_C(0x61)},
        {{3.0f, 7, 5.0, 1}, UINT32_C(0x62)}
    };
    if (vo4_p13_structexports_sum_nested_array(context, nested_values, 2, &total) != VO4_OK ||
        total != 11 ||
        vo4_p13_structexports_sum_nested_array(context, nested_values, SIZE_MAX, &total) !=
            VO4_INVALID_ARGUMENT || total != 11 ||
        vo4_p13_structexports_bump_nested_array(context, nested_values, 2,
            &array_result) != VO4_OK || array_result != 14 ||
        nested_values[0].v_value.v_count != 14 ||
        vo4_p13_structexports_catch_array(context, values, 3, &array_result) != VO4_OK ||
        array_result != 25 || values[0] != 25)
        return 13;
    nested_values[0].v_marker = UINT32_C(0x110000);
    if (vo4_p13_structexports_sum_nested_array(context, nested_values, 2, &total) !=
            VO4_INVALID_ARGUMENT || total != 11)
        return 15;
    nested.v_marker = UINT32_C(0x110000);
    nested_result.v_value.v_count = 73;
    if (vo4_p13_structexports_transform_nested(context, nested, &nested_result) !=
            VO4_INVALID_ARGUMENT ||
        vo4_p13_structexports_copy_pointer(context, &nested, &nested_result) !=
            VO4_INVALID_ARGUMENT ||
        vo4_p13_structexports_update(context, &nested, &updated) !=
            VO4_INVALID_ARGUMENT || updated != 17 ||
        nested_result.v_value.v_count != 73 ||
        vo4_p13_structexports_context_destroy(context) != VO4_OK)
        return 4;
    return 0;
}
