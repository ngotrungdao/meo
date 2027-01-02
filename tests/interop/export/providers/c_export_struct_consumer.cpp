#include "structexports.h"
#include <stddef.h>
#include <stdint.h>

#include "c_export_array_context_checks.h"

struct ExpectedMixed {
    float fraction;
    int32_t count;
    double total;
    bool enabled;
};

static_assert(sizeof(ExpectedMixed) == sizeof(meo_p13_structexports_struct_Mixed), "size");
static_assert(alignof(ExpectedMixed) == alignof(meo_p13_structexports_struct_Mixed), "alignment");
static_assert(offsetof(ExpectedMixed, fraction) ==
              offsetof(meo_p13_structexports_struct_Mixed, fraction), "fraction");
static_assert(offsetof(ExpectedMixed, count) ==
              offsetof(meo_p13_structexports_struct_Mixed, countValue), "count");
static_assert(offsetof(ExpectedMixed, total) ==
              offsetof(meo_p13_structexports_struct_Mixed, total), "total");
static_assert(offsetof(ExpectedMixed, enabled) ==
              offsetof(meo_p13_structexports_struct_Mixed, enabled), "enabled");
static_assert(sizeof(decltype(meo_p13_structexports_struct_Mixed::enabled)) == sizeof(bool), "bool");

int main() {
    if (array_context_checks()) return 60;
    meo_context *context = nullptr;
    meo_p13_structexports_struct_Mixed input{0.5f, 20, 1.25, true};
    meo_p13_structexports_struct_Mixed result{};
    if (meo_p13_structexports_context_create(&context) != MEO_OK)
        return 1;
    if (meo_p13_structexports_transform(context, input, &result) != MEO_OK ||
        result.fraction != 2.0f || result.countValue != 17 ||
        result.total != 2.5 || result.enabled)
        return 2;
    meo_p13_structexports_struct_Nested nested{{3.0f, 4, 5.0, true}, 65};
    if (meo_p13_structexports_copy_pointer(context, &nested, &nested) != MEO_OK ||
        nested.valueData.countValue != 4 ||
        meo_p13_structexports_copy_pointer(context, nullptr, &nested) != MEO_INVALID_ARGUMENT)
        return 3;
    int32_t updated = 0;
    if (meo_p13_structexports_update(context, &nested, &updated) != MEO_OK ||
        updated != 14 || nested.valueData.countValue != 15 ||
        meo_p13_structexports_update_two(context, &nested, &nested) != MEO_INVALID_ARGUMENT ||
        nested.valueData.countValue != 15 ||
        meo_p13_structexports_update_fail(context, &nested) != MEO_EXCEPTION ||
        nested.valueData.countValue != 15)
        return 4;
    int32_t values[] = {3, 8};
    int64_t total = 0;
    if (meo_p13_structexports_sum_array(context, values, 2, &total) != MEO_OK ||
        total != 11 ||
        meo_p13_structexports_update_array(context, values, 2, &updated) != MEO_OK ||
        updated != 2 || values[0] != 6 || values[1] != 11 ||
        meo_p13_structexports_fail_array(context, values, 2, &updated) != MEO_EXCEPTION ||
        updated != 2 ||
        values[0] != 6 || values[1] != 11)
        return 5;
    meo_bool is_null = 0;
    int32_t empty = 0;
    if (meo_p13_structexports_array_is_null(context, nullptr, 0, &is_null) != MEO_OK ||
        !is_null ||
        meo_p13_structexports_array_is_null(context, &empty, 0, &is_null) != MEO_OK ||
        is_null ||
        meo_p13_structexports_sum_array(context, nullptr, 1, &total) !=
            MEO_INVALID_ARGUMENT || total != 11)
        return 6;

    meo_p13_structexports_struct_Nested items[] = {
        {{1.0f, 4, 2.0, false}, UINT32_C(0x61)},
        {{3.0f, 7, 5.0, true}, UINT32_C(0x62)}
    };
    if (meo_p13_structexports_sum_nested_array(context, items, 2, &total) != MEO_OK ||
        total != 11 ||
        meo_p13_structexports_bump_nested_array(context, items, 2, &updated) != MEO_OK ||
        updated != 14 || items[0].valueData.countValue != 14 ||
        meo_p13_structexports_sum_nested_array(context, items, SIZE_MAX, &total) !=
            MEO_INVALID_ARGUMENT || total != 11)
        return 7;

    /* Reject output overlap before reading or publishing either output. */
    nested.valueData.countValue = 15;
    if (meo_p13_structexports_update_array_and_struct(
            context, reinterpret_cast<int32_t *>(&nested), 3, &nested, &updated) !=
            MEO_INVALID_ARGUMENT ||
        nested.valueData.countValue != 15)
        return 8;
    meo_p13_structexports_array_int8 a_i8{};
    meo_p13_structexports_array_int16 a_i16{};
    meo_p13_structexports_array_int32 a_i32{};
    meo_p13_structexports_array_int64 a_i64{};
    meo_p13_structexports_array_uint8 a_u8{};
    meo_p13_structexports_array_uint16 a_u16{};
    meo_p13_structexports_array_uint32 a_u32{};
    meo_p13_structexports_array_uint64 a_u64{};
    meo_p13_structexports_array_float32 a_f32{};
    meo_p13_structexports_array_float64 a_f64{};
    meo_p13_structexports_array_bool a_bool{};
    meo_p13_structexports_array_char4 a_char4{};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 a_nested{};
    static_assert(sizeof(*a_bool.data) == sizeof(bool), "typed bool array");
    int32_t produced = 0;
    meo_context *other_context = nullptr;
    if (meo_p13_structexports_context_create(&other_context) != MEO_OK ||
        meo_p13_structexports_create_value_arrays(context, &a_i8, &a_i16,
            &a_i32, &a_i64, &a_u8, &a_u16, &a_u32, &a_u64, &a_f32, &a_f64,
            &a_bool, &a_char4, &a_nested, &produced) != MEO_OK ||
        produced != 13 || a_i32.data[0] != -32000 ||
        a_char4.data[0] != UINT32_C(0x1f642) ||
        a_nested.data[0].valueData.countValue != 42 ||
        a_nested.data[0].markerValue != UINT32_C(0x7a) ||
        meo_p13_structexports_context_destroy(context) != MEO_BUSY)
        return 9;
    meo_p13_structexports_array_int32 stale = a_i32;
    meo_p13_structexports_array_float32 wrong_type{
        reinterpret_cast<float *>(a_i32.data), a_i32.length, a_i32.element_size, a_i32._token
    };
    if (meo_p13_structexports_array_release_float32(context, &wrong_type) !=
            MEO_INVALID_ARGUMENT || wrong_type._token != a_i32._token ||
        a_i32.data[0] != -32000)
        return 14;
    if (meo_p13_structexports_array_release_int32(other_context, &a_i32) !=
            MEO_INVALID_ARGUMENT || a_i32._token != stale._token ||
        a_i32.data != stale.data || a_i32.length != stale.length ||
        a_i32.element_size != stale.element_size ||
        meo_p13_structexports_array_release_int32(context, &a_i32) != MEO_OK ||
        meo_p13_structexports_array_release_int32(context, &a_i32) != MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_array_release_int32(context, &stale) != MEO_INVALID_ARGUMENT)
        return 10;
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
        return 11;
    meo_p13_structexports_array_int32 empty_owned{};
    if (meo_p13_structexports_create_empty_array(context, &empty_owned) != MEO_OK ||
        empty_owned.data || empty_owned.length || !empty_owned._token)
        return 12;
    meo_p13_structexports_array_float32 wrong_empty{
        nullptr, empty_owned.length, empty_owned.element_size, empty_owned._token
    };
    if (meo_p13_structexports_array_release_float32(context, &wrong_empty) !=
            MEO_INVALID_ARGUMENT || wrong_empty._token != empty_owned._token ||
        meo_p13_structexports_array_release_int32(context, &empty_owned) != MEO_OK)
        return 15;
    meo_p13_structexports_array_int32 failed_owned{};
    int32_t untouched = 53;
    if (meo_p13_structexports_fail_array_result(context, &failed_owned, &untouched) !=
            MEO_EXCEPTION || failed_owned._token || untouched != 53)
        return 13;
    return meo_p13_structexports_context_destroy(other_context) == MEO_OK &&
           meo_p13_structexports_context_destroy(context) == MEO_OK ? 0 : 3;
}
