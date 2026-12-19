#include "outputs.h"
#include <string.h>

typedef vo4_p7_outputs_array_map_string_list_set_string Groups;
typedef vo4_p7_outputs_array_set_int64 Ids;
typedef vo4_p7_outputs_array_set_uint64 Other;
typedef vo4_p7_outputs_array_list_list_string Rows;

static int matches(vo4_string_view s, const char *text) {
    return s.length == strlen(text) && (s.length ? !memcmp(s.data, text, s.length) : !s.data);
}

int main(void) {
    vo4_context *ctx = NULL, *other = NULL;
    Groups groups = {0};
    Ids ids = {0};
    Other different = {0};
    Rows rows = {0};
    int64_t result = 11;
    if (vo4_p7_outputs_abi_version() != UINT32_C(0x00020005) ||
        vo4_p7_outputs_context_create(&ctx) || vo4_p7_outputs_context_create(&other)) return 1;
    if (vo4_p7_outputs_fail(ctx, &ids) != VO4_EXCEPTION || ids.data || ids._token) return 2;
    if (vo4_p7_outputs_make(ctx, &groups, &ids, &rows, (int64_t *)&rows) != VO4_INVALID_ARGUMENT ||
        groups._token || ids._token || rows._token) return 3;
    if (vo4_p7_outputs_make(ctx, &groups, &ids, &rows, &result) || result != 37 ||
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
    if (vo4_p7_outputs_context_destroy(ctx) != VO4_BUSY ||
        vo4_p7_outputs_array_release_map_string_list_set_string(other, &groups) != VO4_INVALID_ARGUMENT)
        return 5;
    memcpy(&different, &ids, sizeof(ids));
    if (vo4_p7_outputs_array_release_set_uint64(ctx, &different) != VO4_INVALID_ARGUMENT) return 6;
    Groups stale = groups;
    if (vo4_p7_outputs_array_release_map_string_list_set_string(ctx, &groups) ||
        groups.data || groups.length || groups.element_size || groups._token ||
        vo4_p7_outputs_array_release_map_string_list_set_string(ctx, &stale) != VO4_INVALID_ARGUMENT ||
        vo4_p7_outputs_array_release_list_list_string(ctx, &rows) ||
        vo4_p7_outputs_array_release_set_int64(ctx, &ids)) return 7;
    memset(&different, 0, sizeof(different));
    if (vo4_p7_outputs_empty(ctx, &ids, &different) || ids.length || ids.data ||
        !ids._token || ids.element_size != sizeof(int64_t) ||
        vo4_p7_outputs_array_release_set_uint64(ctx, &different) ||
        vo4_p7_outputs_array_release_set_int64(ctx, &ids)) return 8;
    vo4_p7_outputs_array_map_string_list_vo4_t6f757470757473_m6f757470757473_s506f696e74 points = {0};
    if (vo4_p7_outputs_points(ctx, &points) || points.length != 1 ||
        points.data[0].value.length != 1 || points.data[0].value.data[0].v_x != 17 ||
        points.data[0].value.data[0].v_label != 'A' ||
        vo4_p7_outputs_array_release_map_string_list_vo4_t6f757470757473_m6f757470757473_s506f696e74(ctx, &points))
        return 9;
    return vo4_p7_outputs_context_destroy(ctx) || vo4_p7_outputs_context_destroy(other);
}
