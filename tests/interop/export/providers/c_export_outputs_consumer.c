#include "outputs.h"
#include <string.h>

typedef meo_p7_outputs_array_map_string_list_set_string Groups;
typedef meo_p7_outputs_array_set_int64 Ids;
typedef meo_p7_outputs_array_set_uint64 Other;
typedef meo_p7_outputs_array_list_list_string Rows;

static int matches(meo_string_view s, const char *text) {
    return s.length == strlen(text) && (s.length ? !memcmp(s.data, text, s.length) : !s.data);
}

int main(void) {
    meo_context *ctx = NULL, *other = NULL;
    Groups groups = {0};
    Ids ids = {0};
    Other different = {0};
    Rows rows = {0};
    int64_t result = 11;
    if (meo_p7_outputs_abi_version() != UINT32_C(0x00020005) ||
        meo_p7_outputs_context_create(&ctx) || meo_p7_outputs_context_create(&other)) return 1;
    if (meo_p7_outputs_fail(ctx, &ids) != MEO_EXCEPTION || ids.data || ids._token) return 2;
    if (meo_p7_outputs_make(ctx, &groups, &ids, &rows, (int64_t *)&rows) != MEO_INVALID_ARGUMENT ||
        groups._token || ids._token || rows._token) return 3;
    if (meo_p7_outputs_make(ctx, &groups, &ids, &rows, &result) || result != 37 ||
        groups.length != 2 || groups.element_size != sizeof(*groups.data) ||
        !matches(groups.data[0].key, "odd") || !matches(groups.data[1].key, "empty") ||
        groups.data[1].value.data || groups.data[1].value.length ||
        groups.data[0].value.length != 2 || groups.data[0].value.data[0].length != 2 ||
        !matches(groups.data[0].value.data[0].data[0], "red") ||
        !matches(groups.data[0].value.data[0].data[1], "") ||
        groups.data[0].value.data[1].length || groups.data[0].value.data[1].data ||
        ids.length != 2 || ids.data[0] != 9 || ids.data[1] != -4 ||
        rows.length != 2 || !matches(rows.data[0].data[0], "abc") ||
        !matches(rows.data[1].data[0], "next")) return 4;
    if (meo_p7_outputs_context_destroy(ctx) != MEO_BUSY ||
        meo_p7_outputs_array_release_map_string_list_set_string(other, &groups) != MEO_INVALID_ARGUMENT)
        return 5;
    memcpy(&different, &ids, sizeof(ids));
    if (meo_p7_outputs_array_release_set_uint64(ctx, &different) != MEO_INVALID_ARGUMENT) return 6;
    Groups stale = groups;
    if (meo_p7_outputs_array_release_map_string_list_set_string(ctx, &groups) ||
        groups.data || groups.length || groups.element_size || groups._token ||
        meo_p7_outputs_array_release_map_string_list_set_string(ctx, &stale) != MEO_INVALID_ARGUMENT ||
        meo_p7_outputs_array_release_list_list_string(ctx, &rows) ||
        meo_p7_outputs_array_release_set_int64(ctx, &ids)) return 7;
    memset(&different, 0, sizeof(different));
    if (meo_p7_outputs_empty(ctx, &ids, &different) || ids.length || ids.data ||
        !ids._token || ids.element_size != sizeof(int64_t) ||
        meo_p7_outputs_array_release_set_uint64(ctx, &different) ||
        meo_p7_outputs_array_release_set_int64(ctx, &ids)) return 8;
    meo_p7_outputs_array_map_string_list_meo_t6f757470757473_m6f757470757473_s506f696e74 points = {0};
    if (meo_p7_outputs_points(ctx, &points) || points.length != 1 ||
        points.data[0].value.length != 1 || points.data[0].value.data[0].xValue != 17 ||
        points.data[0].value.data[0].labelValue != 'A' ||
        meo_p7_outputs_array_release_map_string_list_meo_t6f757470757473_m6f757470757473_s506f696e74(ctx, &points))
        return 9;
    return meo_p7_outputs_context_destroy(ctx) || meo_p7_outputs_context_destroy(other);
}
