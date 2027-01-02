#include "inputs.h"

int main(void) {
    meo_context *ctx = NULL;
    if (meo_p6_inputs_abi_version() != UINT32_C(0x00020004) ||
        meo_p6_inputs_context_create(&ctx)) return 1;
    const unsigned char row[] = "row", red[] = "red", bad[] = {0xff};
    meo_string_view tags[] = {{red, 3}, {NULL, 0}};
    meo_i6_inputs_0_1_inspect_view sets[] = {{tags, 2}, {NULL, 0}};
    meo_i6_inputs_0_0_inspect_pair groups[] = {
        {{row, 3}, {sets, 2}}, {{row, 3}, {NULL, 0}}
    };
    int64_t ids[] = {7, 7}, result = 101;
    int32_t flag = 5;
#define REJECT(data, n, count) \
    if (meo_p6_inputs_inspect(ctx, data, n, ids, count, &flag, 1, &result) != \
        MEO_INVALID_ARGUMENT || flag != 5 || result != 101) return __LINE__
    REJECT(NULL, 1, 1);
    REJECT(groups, SIZE_MAX, 1);
    REJECT(groups, 2, 1);
    REJECT(groups, 1, 2);
    tags[1] = tags[0];
    REJECT(groups, 1, 1);
    tags[1].data = bad; tags[1].length = 1;
    REJECT(groups, 1, 1);
    tags[1].data = NULL;
    REJECT(groups, 1, 1);
    tags[1].length = 0;
    sets[1].length = 1;
    REJECT(groups, 1, 1);
    sets[1].length = 0;
    if (meo_p6_inputs_calls(ctx, &result) || result != 0) return 2;
    if (meo_p6_inputs_inspect(ctx, groups, 1, ids, 1, &flag, 1, &result) ||
        result != 2 || flag != 9 || ids[0] != 7 || tags[0].length != 3) return 3;
    if (meo_p6_inputs_inspect(ctx, NULL, 0, NULL, 0, &flag, 1, &result) || result != -1) return 4;
    if (meo_p6_inputs_inspect(ctx, groups, 0, NULL, 0, &flag, 1, &result) || result != 0) return 5;
    const unsigned char name[] = "name";
    meo_i6_inputs_0_0_lookup_pair names[] = {{3, {name, 4}}};
    meo_p6_inputs_struct_Point point = {3, 0xd800};
    meo_i6_inputs_1_0_lookup_view rows[] = {{&point, 1}};
    if (meo_p6_inputs_lookup(ctx, names, 1, rows, 1, &result) != MEO_INVALID_ARGUMENT || result) return 6;
    point.labelValue = 'a';
    if (meo_p6_inputs_lookup(ctx, names, 1, rows, 1, &result) || result != 42) return 7;
    if (meo_p6_inputs_inspect(ctx, groups, 1, ids, 1, &flag, 1, ids) || ids[0] != 2) return 8;
    unsigned char bytes[] = "red";
    meo_string_view word = {bytes, 3};
    meo_i6_inputs_0_0_save_view words = {&word, 1};
    if (meo_p6_inputs_save(ctx, &words, 1)) return 9;
    bytes[0] = 'b';
    meo_bool saved = 0;
    if (meo_p6_inputs_saved(ctx, &saved) || !saved) return 10;
    return meo_p6_inputs_context_destroy(ctx);
}
