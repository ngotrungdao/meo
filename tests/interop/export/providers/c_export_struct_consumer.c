#include "structexports.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_export_array_context_checks.h"

typedef struct {
    float fraction;
    int32_t count;
    double total;
    meo_bool enabled;
} ExpectedMixed;

_Static_assert(sizeof(ExpectedMixed) == sizeof(meo_p13_structexports_struct_Mixed),
               "Mixed size mismatch");
_Static_assert(_Alignof(ExpectedMixed) == _Alignof(meo_p13_structexports_struct_Mixed),
               "Mixed alignment mismatch");
_Static_assert(offsetof(ExpectedMixed, fraction) ==
               offsetof(meo_p13_structexports_struct_Mixed, fraction), "fraction offset");
_Static_assert(offsetof(ExpectedMixed, count) ==
               offsetof(meo_p13_structexports_struct_Mixed, countValue), "count offset");
_Static_assert(offsetof(ExpectedMixed, total) ==
               offsetof(meo_p13_structexports_struct_Mixed, total), "total offset");
_Static_assert(offsetof(ExpectedMixed, enabled) ==
               offsetof(meo_p13_structexports_struct_Mixed, enabled), "enabled offset");

int main(void) {
    if (array_context_checks()) return 60;
    meo_context *context = NULL;
    meo_p13_structexports_struct_Mixed input = {1.25f, 19, 8.5, 1};
    meo_p13_structexports_struct_Mixed result = {0};
    meo_p13_structexports_struct_Nested nested = {{2.0f, -4, 9.0, 0}, UINT32_C(0x1f642)};
    meo_p13_structexports_struct_Nested nested_result = {0};
    if (meo_p13_structexports_context_create(&context) != MEO_OK)
        return 1;
    if (meo_p13_structexports_transform(context, input, &result) != MEO_OK ||
        result.fraction != 2.75f || result.countValue != 16 ||
        result.total != 17.0 || result.enabled != 0)
        return 2;
    if (meo_p13_structexports_transform_nested(context, nested, &nested_result) != MEO_OK ||
        nested_result.valueData.fraction != 4.0f ||
        nested_result.valueData.countValue != 1 ||
        nested_result.valueData.total != 5.0 ||
        nested_result.valueData.enabled != 1 ||
        nested_result.markerValue != UINT32_C(0x1f642))
        return 3;
    if (meo_p13_structexports_copy_pointer(context, &nested, &nested) != MEO_OK ||
        nested.valueData.countValue != -4 || nested.markerValue != UINT32_C(0x1f642) ||
        meo_p13_structexports_copy_pointer(context, NULL, &nested_result) != MEO_INVALID_ARGUMENT ||
        nested_result.valueData.countValue != 1)
        return 5;
    if (meo_p13_structexports_fail_pointer(context, &nested, &nested_result) != MEO_EXCEPTION ||
        nested_result.valueData.countValue != 1 ||
        meo_p13_structexports_call_pointer(context, nested, &nested_result) != MEO_OK ||
        nested_result.valueData.countValue != -4)
        return 6;
    int32_t updated = 0;
    if (meo_p13_structexports_update(context, &nested, &updated) != MEO_OK ||
        updated != 6 || nested.valueData.countValue != 7 ||
        meo_p13_structexports_update_fail(context, &nested) != MEO_EXCEPTION ||
        nested.valueData.countValue != 7 ||
        meo_p13_structexports_update(context, NULL, &updated) != MEO_INVALID_ARGUMENT ||
        updated != 6 ||
        meo_p13_structexports_update_two(context, &nested, &nested) != MEO_INVALID_ARGUMENT ||
        nested.valueData.countValue != 7 ||
        meo_p13_structexports_update(context, &nested, &nested.valueData.countValue) != MEO_INVALID_ARGUMENT ||
        nested.valueData.countValue != 7 ||
        meo_p13_structexports_call_update(context, nested, &updated) != MEO_OK ||
        updated != 17 || nested.valueData.countValue != 7)
        return 7;
    nested_result = nested;
    if (meo_p13_structexports_update_two(context, &nested, &nested_result) != MEO_OK ||
        nested.valueData.countValue != 8 || nested_result.valueData.countValue != 9)
        return 8;
    if (meo_p13_structexports_update_buffer(context, &nested, NULL, 0,
            (meo_buffer *)(void *)&nested) != MEO_INVALID_ARGUMENT ||
        nested.valueData.countValue != 8)
        return 9;
    meo_buffer buffer = {0};
    unsigned char byte = 3;
    if (meo_p13_structexports_update_buffer(context, &nested, &byte, 1, &buffer) != MEO_OK ||
        nested.valueData.countValue != 55 || byte != 3 || buffer.length != 1 ||
        buffer.data[0] != 9 || meo_p13_structexports_buffer_release(&buffer) != MEO_OK)
        return 10;
    /* A byte input may partially overlap a mutable struct output. It is
       snapshotted before either result is published. */
    unsigned char before[sizeof nested];
    memcpy(before, &nested, sizeof nested);
    if (meo_p13_structexports_update_buffer(context, &nested,
            (const unsigned char *)&nested + 1, sizeof nested - 1, &buffer) != MEO_OK ||
        buffer.length != sizeof nested - 1 || buffer.data[0] != 9 ||
        memcmp(buffer.data + 1, before + 2, sizeof nested - 2) ||
        meo_p13_structexports_buffer_release(&buffer) != MEO_OK)
        return 11;
    int32_t values[] = {2, -3, 5};
    int32_t array_result = -1;
    int64_t total = -1;
    meo_bool array_is_null = 0;
    if (meo_p13_structexports_sum_array(context, values, 3, &total) != MEO_OK ||
        total != 4 || values[0] != 2 ||
        meo_p13_structexports_update_array(context, values, 3, &array_result) != MEO_OK ||
        array_result != 3 || values[0] != 5 || values[1] != 0 || values[2] != 8 ||
        meo_p13_structexports_fail_array(context, values, 3, &array_result) != MEO_EXCEPTION ||
        array_result != 3 ||
        values[0] != 5 || values[1] != 0 || values[2] != 8 ||
        meo_p13_structexports_update_array(context, NULL, 0, &array_result) != MEO_OK ||
        array_result != 0 ||
        meo_p13_structexports_sum_array(context, NULL, 0, &total) != MEO_OK || total != 0 ||
        meo_p13_structexports_array_is_null(context, NULL, 0, &array_is_null) != MEO_OK ||
        !array_is_null ||
        meo_p13_structexports_array_is_null(context, values, 0, &array_is_null) != MEO_OK ||
        array_is_null ||
        meo_p13_structexports_sum_array(context, NULL, 1, &total) != MEO_INVALID_ARGUMENT ||
        total != 0 ||
        meo_p13_structexports_sum_array(context, values, (size_t)INT64_MAX + 1, &total) !=
            MEO_INVALID_ARGUMENT || total != 0)
        return 12;
    int32_t other[] = {7, 11};
    meo_status array_status = meo_p13_structexports_update_two_arrays(context, values, 3,
        other, 2, &array_result);
    if (array_status != MEO_OK) return 20 + array_status;
    if (values[0] != 6 || other[0] != 9 || array_result != 3) return 30;
    if (
        meo_p13_structexports_update_two_arrays(context, values, 3, values + 1, 2,
            &array_result) != MEO_INVALID_ARGUMENT || values[0] != 6 || values[1] != 0)
        return 15;
    if (
        meo_p13_structexports_update_array(context, values, 3, values) !=
            MEO_INVALID_ARGUMENT || values[0] != 6)
        return 16;
    if (
        meo_p13_structexports_resize_array(context, values, 3, &array_result) !=
            MEO_FAILED || array_result != 3 || values[0] != 6 || values[1] != 0)
        return 17;
    array_status = meo_p13_structexports_update_array_and_struct(context,
        (int32_t *)&nested, 3, &nested, &array_result);
    if (array_status != MEO_INVALID_ARGUMENT) return 40 + array_status;
    if (nested.valueData.countValue != 55) return 50;
    int32_t before_array_buffer_overlap[] = {values[0], values[1], values[2]};
    array_status = meo_p13_structexports_update_array_and_buffer(context, values, 3,
        NULL, 0, (meo_buffer *)(void *)values, &array_result);
    if (array_status != MEO_INVALID_ARGUMENT ||
        memcmp(values, before_array_buffer_overlap, sizeof values) != 0)
        return 51;
    meo_p13_structexports_struct_Nested nested_values[] = {
        {{1.0f, 4, 2.0, 0}, UINT32_C(0x61)},
        {{3.0f, 7, 5.0, 1}, UINT32_C(0x62)}
    };
    if (meo_p13_structexports_sum_nested_array(context, nested_values, 2, &total) != MEO_OK ||
        total != 11 ||
        meo_p13_structexports_sum_nested_array(context, nested_values, SIZE_MAX, &total) !=
            MEO_INVALID_ARGUMENT || total != 11 ||
        meo_p13_structexports_bump_nested_array(context, nested_values, 2,
            &array_result) != MEO_OK || array_result != 14 ||
        nested_values[0].valueData.countValue != 14 ||
        meo_p13_structexports_catch_array(context, values, 3, &array_result) != MEO_OK ||
        array_result != 25 || values[0] != 25)
        return 13;
    nested_values[0].markerValue = UINT32_C(0x110000);
    if (meo_p13_structexports_sum_nested_array(context, nested_values, 2, &total) !=
            MEO_INVALID_ARGUMENT || total != 11)
        return 15;
    nested.markerValue = UINT32_C(0x110000);
    nested_result.valueData.countValue = 73;
    if (meo_p13_structexports_transform_nested(context, nested, &nested_result) !=
            MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_copy_pointer(context, &nested, &nested_result) !=
            MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_update(context, &nested, &updated) !=
            MEO_INVALID_ARGUMENT || updated != 17 ||
        nested_result.valueData.countValue != 73 ||
        meo_p13_structexports_context_destroy(context) != MEO_OK)
        return 4;

    context = NULL;
    if (meo_p13_structexports_context_create(&context) != MEO_OK)
        return 16;

    meo_p13_structexports_array_int8 a_i8 = {0};
    meo_p13_structexports_array_int16 a_i16 = {0};
    meo_p13_structexports_array_int32 a_i32 = {0};
    meo_p13_structexports_array_int64 a_i64 = {0};
    meo_p13_structexports_array_uint8 a_u8 = {0};
    meo_p13_structexports_array_uint16 a_u16 = {0};
    meo_p13_structexports_array_uint32 a_u32 = {0};
    meo_p13_structexports_array_uint64 a_u64 = {0};
    meo_p13_structexports_array_float32 a_f32 = {0};
    meo_p13_structexports_array_float64 a_f64 = {0};
    meo_p13_structexports_array_bool a_bool = {0};
    meo_p13_structexports_array_char4 a_char4 = {0};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 a_nested = {0};
    int32_t produced = -1;
    meo_context *other_context = NULL;
    if (meo_p13_structexports_context_create(&other_context) != MEO_OK ||
        meo_p13_structexports_create_value_arrays(context, &a_i8, &a_i16, &a_i32,
            &a_i64, &a_u8, &a_u16, &a_u32, &a_u64, &a_f32, &a_f64,
            &a_bool, &a_char4, &a_nested, &produced) != MEO_OK ||
        produced != 13 || a_i8.length != 1 || a_i8.data[0] != -8 ||
        a_i16.length != 1 || a_i16.data[0] != -1600 ||
        a_i32.length != 1 || a_i32.data[0] != -32000 ||
        a_i64.length != 1 || a_i64.data[0] != -64000 ||
        a_u8.data[0] != 8 || a_u16.data[0] != 1600 ||
        a_u32.data[0] != 32000 || a_u64.data[0] != 64000 ||
        a_f32.data[0] != 1.25f || a_f64.data[0] != 2.5 ||
        !a_bool.data[0] || a_char4.data[0] != UINT32_C(0x1f642) ||
        a_nested.length != 1 || a_nested.data[0].valueData.countValue != 42 ||
        a_nested.data[0].valueData.fraction != 3.5f ||
        a_nested.data[0].markerValue != UINT32_C(0x7a) ||
        a_nested.element_size != sizeof(*a_nested.data) ||
        meo_p13_structexports_context_destroy(context) != MEO_BUSY)
        return 21;
    meo_p13_structexports_array_int32 stale_i32 = a_i32;
    meo_p13_structexports_array_float32 wrong_type = {
        (float *)(void *)a_i32.data, a_i32.length, a_i32.element_size, a_i32._token
    };
    if (meo_p13_structexports_array_release_float32(context, &wrong_type) !=
            MEO_INVALID_ARGUMENT || wrong_type._token != a_i32._token ||
        a_i32.data[0] != -32000)
        return 52;
    if (meo_p13_structexports_array_release_int32(other_context, &a_i32) !=
            MEO_INVALID_ARGUMENT || a_i32._token == 0 ||
        meo_p13_structexports_array_release_int32(context, &a_i32) != MEO_OK ||
        a_i32.data || a_i32.length || a_i32._token ||
        meo_p13_structexports_array_release_int32(context, &stale_i32) !=
            MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_array_release_int32(context, &a_i32) !=
            MEO_INVALID_ARGUMENT)
        return 22;
    if (meo_p13_structexports_array_release_int8(context, &a_i8) ||
        meo_p13_structexports_array_release_int16(context, &a_i16) ||
        meo_p13_structexports_array_release_int64(context, &a_i64) ||
        meo_p13_structexports_array_release_uint8(context, &a_u8) ||
        meo_p13_structexports_array_release_uint16(context, &a_u16) ||
        meo_p13_structexports_array_release_uint32(context, &a_u32) ||
        meo_p13_structexports_array_release_uint64(context, &a_u64) ||
        meo_p13_structexports_array_release_float32(context, &a_f32) ||
        meo_p13_structexports_array_release_float64(context, &a_f64) ||
        meo_p13_structexports_array_release_bool(context, &a_bool) ||
        meo_p13_structexports_array_release_char4(context, &a_char4) ||
        meo_p13_structexports_array_release_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564(context, &a_nested))
        return 23;
    meo_p13_structexports_array_int32 empty_owned = {0};
    if (meo_p13_structexports_create_empty_array(context, &empty_owned) != MEO_OK ||
        empty_owned.data || empty_owned.length || empty_owned.element_size != sizeof(int32_t) ||
        !empty_owned._token)
        return 24;
    meo_p13_structexports_array_float32 wrong_empty = {
        NULL, empty_owned.length, empty_owned.element_size, empty_owned._token
    };
    if (meo_p13_structexports_array_release_float32(context, &wrong_empty) !=
            MEO_INVALID_ARGUMENT || wrong_empty._token != empty_owned._token ||
        meo_p13_structexports_array_release_int32(context, &empty_owned) != MEO_OK)
        return 53;
    int32_t unchanged_result = 91;
    meo_p13_structexports_array_int32 failed_owned = {0};
    if (meo_p13_structexports_fail_array_result(context, &failed_owned, &unchanged_result) !=
            MEO_EXCEPTION || failed_owned._token || failed_owned.data ||
        unchanged_result != 91)
        return 25;
    if (meo_p13_structexports_create_value_arrays(context, &a_i8, &a_i16,
            (meo_p13_structexports_array_int32 *)(void *)&unchanged_result,
            &a_i64, &a_u8, &a_u16, &a_u32, &a_u64, &a_f32, &a_f64,
            &a_bool, &a_char4, &a_nested, &unchanged_result) != MEO_INVALID_ARGUMENT ||
        unchanged_result != 91 ||
        meo_p13_structexports_context_destroy(other_context) != MEO_OK ||
        meo_p13_structexports_context_destroy(context) != MEO_OK)
        return 26;
    return 0;
}
