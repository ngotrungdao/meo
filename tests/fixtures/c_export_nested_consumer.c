#ifndef C_EXPORT_NESTED_HEADER_INCLUDED
#define C_EXPORT_NESTED_HEADER_INCLUDED
#include "nested.h"
#endif
#include <stdint.h>
#include <string.h>

int main(void) {
    vo4_context *context = NULL, *other = NULL;
    static const int32_t first_values[] = {3, -4};
    static const int32_t last_values[] = {9};
    vo4_p6_nested_list_int32_view input[] = {
        {first_values, 2},
        {NULL, 0},
        {last_values, 1}
    };
    vo4_p6_nested_list_int32_view nonnull_empty = {NULL, 0};
    vo4_p6_nested_array_list_int32 rows = {0}, empty = {0}, failed = {0};
    vo4_p6_nested_array_list_int32 stale;
    vo4_p6_nested_array_int32 wrong = {0};
    int64_t result = -1;
    vo4_bool flag = 0;

    if (vo4_p6_nested_abi_version() != UINT32_C(0x00020003) ||
        vo4_p6_nested_context_create(&context) ||
        vo4_p6_nested_context_create(&other))
        return 1;
    if (vo4_p6_nested_input_is_null(context, input, 3, &flag) || flag)
        return 2;
    if (vo4_p6_nested_inspect(context, input, 3, &result) || result != 11)
        return 2;
    if (vo4_p6_nested_roundtrip(context, input, 3, &rows, &result) ||
        result != 3 || rows.length != 3 || !rows.data ||
        rows.element_size != sizeof(*rows.data) ||
        rows.data[0].length != 2 || rows.data[0].data[0] != 3 ||
        rows.data[0].data[1] != -4 ||
        rows.data[1].length != 0 || rows.data[1].data != NULL ||
        rows.data[2].length != 1 || rows.data[2].data[0] != 9)
        return 2;
    if (vo4_p6_nested_array_release_list_int32(context, &rows))
        return 2;
    if (vo4_p6_nested_input_is_null(context, NULL, 0, &flag) || !flag ||
        vo4_p6_nested_input_is_null(context, &nonnull_empty, 0, &flag) || flag ||
        vo4_p6_nested_inspect(context, NULL, 0, &result) || result != 0)
        return 3;

    result = 77;
    if (vo4_p6_nested_inspect(context, NULL, 1, &result) != VO4_INVALID_ARGUMENT ||
        result != 77)
        return 4;
    if (vo4_p6_nested_inspect(context, input, SIZE_MAX / sizeof(*input) + 1, &result) !=
            VO4_INVALID_ARGUMENT || result != 77)
        return 4;
    vo4_p6_nested_list_int32_view invalid[] = {{NULL, 1}};
    if (vo4_p6_nested_inspect(context, invalid, 1, &result) != VO4_INVALID_ARGUMENT ||
        result != 77)
        return 5;
    invalid[0].length = (size_t)INT64_MAX;
    invalid[0].data = (const int32_t *)(uintptr_t)1;
    if (vo4_p6_nested_inspect(context, invalid, 1, &result) != VO4_INVALID_ARGUMENT ||
        result != 77)
        return 6;
    vo4_p6_nested_list_int32_view overflowing_sum[] = {
        {(const int32_t *)(uintptr_t)0x1000, SIZE_MAX / sizeof(int32_t) - 2048},
        {(const int32_t *)(uintptr_t)0x1000, SIZE_MAX / sizeof(int32_t) - 2048}
    };
    if (vo4_p6_nested_inspect(context, overflowing_sum, 2, &result) !=
            VO4_INVALID_ARGUMENT || result != 77)
        return 6;

    if (vo4_p6_nested_make_rows(context, &empty) ||
        empty.length != 3 || !empty.data ||
        empty.data[0].length != 0 || empty.data[0].data ||
        empty.data[1].length != 2 || empty.data[1].data[0] != -7 ||
        empty.data[1].data[1] != 0 ||
        empty.data[2].length != 1 || empty.data[2].data[0] != 42)
        return 7;
    stale = empty;
    memcpy(&wrong, &empty, sizeof wrong);
    if (vo4_p6_nested_array_release_int32(context, &wrong) != VO4_INVALID_ARGUMENT ||
        wrong._token != empty._token ||
        vo4_p6_nested_array_release_list_int32(other, &empty) != VO4_INVALID_ARGUMENT ||
        vo4_p6_nested_context_destroy(context) != VO4_BUSY ||
        vo4_p6_nested_array_release_list_int32(context, &empty) ||
        vo4_p6_nested_array_release_list_int32(context, &stale) != VO4_INVALID_ARGUMENT)
        return 8;
    if (vo4_p6_nested_make_empty(context, &empty) ||
        empty.data || empty.length || empty.element_size != sizeof(*empty.data) ||
        !empty._token || vo4_p6_nested_array_release_list_int32(context, &empty))
        return 9;

    vo4_p6_nested_array_list_int32 first = {0}, second = {0};
    if (vo4_p6_nested_make_pair(context, &first, &second) ||
        first.length != 1 || first.data[0].length != 1 || first.data[0].data[0] != 11 ||
        second.length != 1 || second.data[0].data[0] != 22 ||
        vo4_p6_nested_array_release_list_int32(context, &first) ||
        vo4_p6_nested_array_release_list_int32(context, &second))
        return 10;

    /* A read-only input may alias an output: it is copied before publication. */
    vo4_p6_nested_array_list_int32 alias = {0};
    result = -1;
    if (vo4_p6_nested_roundtrip(context,
            (const vo4_p6_nested_list_int32_view *)(const void *)&alias, 1,
            &alias, &result) ||
        result != 1 || alias.length != 1 || alias.data[0].length != 0 ||
        vo4_p6_nested_array_release_list_int32(context, &alias))
        return 11;

    /* Both overlapping output descriptors and result/output overlap are rejected. */
    memset(&first, 0, sizeof first);
    result = 1234;
    if (vo4_p6_nested_make_pair(context, &first, &first) != VO4_INVALID_ARGUMENT ||
        first._token || result != 1234)
        return 12;
    union { vo4_p6_nested_array_list_int32 array; int64_t value; } overlap = {0};
    if (vo4_p6_nested_roundtrip(context, NULL, 0, &overlap.array, &overlap.value) !=
            VO4_INVALID_ARGUMENT || overlap.value != 0)
        return 13;

    if (vo4_p6_nested_throw_rows(context, &failed) != VO4_EXCEPTION ||
        failed.data || failed.length || failed._token)
        return 14;
    if (vo4_p6_nested_make_rows(context, &rows) ||
        vo4_p6_nested_fatal_rows(context, &failed) != VO4_FATAL ||
        failed.data || failed.length || failed._token ||
        vo4_p6_nested_context_destroy(context) != VO4_BUSY ||
        vo4_p6_nested_array_release_list_int32(context, &rows) ||
        vo4_p6_nested_context_destroy(context) ||
        vo4_p6_nested_context_destroy(other))
        return 15;
    return 0;
}
