#include "structexports.h"
#include <stddef.h>
#include <stdint.h>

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
    return vo4_p13_structexports_context_destroy(context) == VO4_OK ? 0 : 3;
}
