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

static_assert(sizeof(ExpectedMixed) == sizeof(vo4_p13_structexports_struct_Mixed), "size");
static_assert(alignof(ExpectedMixed) == alignof(vo4_p13_structexports_struct_Mixed), "alignment");
static_assert(offsetof(ExpectedMixed, fraction) ==
              offsetof(vo4_p13_structexports_struct_Mixed, v_fraction), "fraction");
static_assert(offsetof(ExpectedMixed, count) ==
              offsetof(vo4_p13_structexports_struct_Mixed, v_count), "count");
static_assert(offsetof(ExpectedMixed, total) ==
              offsetof(vo4_p13_structexports_struct_Mixed, v_total), "total");
static_assert(offsetof(ExpectedMixed, enabled) ==
              offsetof(vo4_p13_structexports_struct_Mixed, v_enabled), "enabled");
static_assert(sizeof(decltype(vo4_p13_structexports_struct_Mixed::v_enabled)) == sizeof(bool), "bool");

int main() {
    if (array_context_checks()) return 60;
    vo4_context *context = nullptr;
    vo4_p13_structexports_struct_Mixed input{0.5f, 20, 1.25, true};
    vo4_p13_structexports_struct_Mixed result{};
    if (vo4_p13_structexports_context_create(&context) != VO4_OK)
        return 1;
    if (vo4_p13_structexports_transform(context, input, &result) != VO4_OK ||
        result.v_fraction != 2.0f || result.v_count != 17 ||
        result.v_total != 2.5 || result.v_enabled)
        return 2;
    vo4_p13_structexports_struct_Nested nested{{3.0f, 4, 5.0, true}, 65};
    if (vo4_p13_structexports_copy_pointer(context, &nested, &nested) != VO4_OK ||
        nested.v_value.v_count != 4 ||
        vo4_p13_structexports_copy_pointer(context, nullptr, &nested) != VO4_INVALID_ARGUMENT)
        return 3;
    int32_t updated = 0;
    if (vo4_p13_structexports_update(context, &nested, &updated) != VO4_OK ||
        updated != 14 || nested.v_value.v_count != 15 ||
        vo4_p13_structexports_update_two(context, &nested, &nested) != VO4_INVALID_ARGUMENT ||
        nested.v_value.v_count != 15 ||
        vo4_p13_structexports_update_fail(context, &nested) != VO4_EXCEPTION ||
        nested.v_value.v_count != 15)
        return 4;
    int32_t values[] = {3, 8};
    int64_t total = 0;
    if (vo4_p13_structexports_sum_array(context, values, 2, &total) != VO4_OK ||
        total != 11 ||
        vo4_p13_structexports_update_array(context, values, 2, &updated) != VO4_OK ||
        updated != 2 || values[0] != 6 || values[1] != 11 ||
        vo4_p13_structexports_fail_array(context, values, 2, &updated) != VO4_EXCEPTION ||
        updated != 2 ||
        values[0] != 6 || values[1] != 11)
        return 5;
    vo4_bool is_null = 0;
    int32_t empty = 0;
    if (vo4_p13_structexports_array_is_null(context, nullptr, 0, &is_null) != VO4_OK ||
        !is_null ||
        vo4_p13_structexports_array_is_null(context, &empty, 0, &is_null) != VO4_OK ||
        is_null ||
        vo4_p13_structexports_sum_array(context, nullptr, 1, &total) !=
            VO4_INVALID_ARGUMENT || total != 11)
        return 6;

    vo4_p13_structexports_struct_Nested items[] = {
        {{1.0f, 4, 2.0, false}, UINT32_C(0x61)},
        {{3.0f, 7, 5.0, true}, UINT32_C(0x62)}
    };
    if (vo4_p13_structexports_sum_nested_array(context, items, 2, &total) != VO4_OK ||
        total != 11 ||
        vo4_p13_structexports_bump_nested_array(context, items, 2, &updated) != VO4_OK ||
        updated != 14 || items[0].v_value.v_count != 14 ||
        vo4_p13_structexports_sum_nested_array(context, items, SIZE_MAX, &total) !=
            VO4_INVALID_ARGUMENT || total != 11)
        return 7;

    /* Reject output overlap before reading or publishing either output. */
    nested.v_value.v_count = 15;
    if (vo4_p13_structexports_update_array_and_struct(
            context, reinterpret_cast<int32_t *>(&nested), 3, &nested, &updated) !=
            VO4_INVALID_ARGUMENT ||
        nested.v_value.v_count != 15)
        return 8;
    vo4_p13_structexports_array_int8 a_i8{};
    vo4_p13_structexports_array_int16 a_i16{};
    vo4_p13_structexports_array_int32 a_i32{};
    vo4_p13_structexports_array_int64 a_i64{};
    vo4_p13_structexports_array_uint8 a_u8{};
    vo4_p13_structexports_array_uint16 a_u16{};
    vo4_p13_structexports_array_uint32 a_u32{};
    vo4_p13_structexports_array_uint64 a_u64{};
    vo4_p13_structexports_array_float32 a_f32{};
    vo4_p13_structexports_array_float64 a_f64{};
    vo4_p13_structexports_array_bool a_bool{};
    vo4_p13_structexports_array_char4 a_char4{};
    vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 a_nested{};
    static_assert(sizeof(*a_bool.data) == sizeof(bool), "typed bool array");
    int32_t produced = 0;
    vo4_context *other_context = nullptr;
    if (vo4_p13_structexports_context_create(&other_context) != VO4_OK ||
        vo4_p13_structexports_create_value_arrays(context, &a_i8, &a_i16,
            &a_i32, &a_i64, &a_u8, &a_u16, &a_u32, &a_u64, &a_f32, &a_f64,
            &a_bool, &a_char4, &a_nested, &produced) != VO4_OK ||
        produced != 13 || a_i32.data[0] != -32000 ||
        a_char4.data[0] != UINT32_C(0x1f642) ||
        a_nested.data[0].v_value.v_count != 42 ||
        a_nested.data[0].v_marker != UINT32_C(0x7a) ||
        vo4_p13_structexports_context_destroy(context) != VO4_BUSY)
        return 9;
    vo4_p13_structexports_array_int32 stale = a_i32;
    vo4_p13_structexports_array_float32 wrong_type{
        reinterpret_cast<float *>(a_i32.data), a_i32.length, a_i32.element_size, a_i32._token
    };
    if (vo4_p13_structexports_array_release_float32(context, &wrong_type) !=
            VO4_INVALID_ARGUMENT || wrong_type._token != a_i32._token ||
        a_i32.data[0] != -32000)
        return 14;
    if (vo4_p13_structexports_array_release_int32(other_context, &a_i32) !=
            VO4_INVALID_ARGUMENT || a_i32._token != stale._token ||
        a_i32.data != stale.data || a_i32.length != stale.length ||
        a_i32.element_size != stale.element_size ||
        vo4_p13_structexports_array_release_int32(context, &a_i32) != VO4_OK ||
        vo4_p13_structexports_array_release_int32(context, &a_i32) != VO4_INVALID_ARGUMENT ||
        vo4_p13_structexports_array_release_int32(context, &stale) != VO4_INVALID_ARGUMENT)
        return 10;
    if (vo4_p13_structexports_array_release_int8(context, &a_i8) ||
        vo4_p13_structexports_array_release_int16(context, &a_i16) ||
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
        return 11;
    vo4_p13_structexports_array_int32 empty_owned{};
    if (vo4_p13_structexports_create_empty_array(context, &empty_owned) != VO4_OK ||
        empty_owned.data || empty_owned.length || !empty_owned._token)
        return 12;
    vo4_p13_structexports_array_float32 wrong_empty{
        nullptr, empty_owned.length, empty_owned.element_size, empty_owned._token
    };
    if (vo4_p13_structexports_array_release_float32(context, &wrong_empty) !=
            VO4_INVALID_ARGUMENT || wrong_empty._token != empty_owned._token ||
        vo4_p13_structexports_array_release_int32(context, &empty_owned) != VO4_OK)
        return 15;
    vo4_p13_structexports_array_int32 failed_owned{};
    int32_t untouched = 53;
    if (vo4_p13_structexports_fail_array_result(context, &failed_owned, &untouched) !=
            VO4_EXCEPTION || failed_owned._token || untouched != 53)
        return 13;
    return vo4_p13_structexports_context_destroy(other_context) == VO4_OK &&
           vo4_p13_structexports_context_destroy(context) == VO4_OK ? 0 : 3;
}
