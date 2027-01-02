#include "edit.h"
#include "c_export_edit_data.h"

int main(void) {
    meo_context *ctx = NULL;
    if (meo_p4_edit_abi_version() != 0x00020009 || meo_p4_edit_context_create(&ctx)) return 1;
    rows[1].data = cells + 1;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT) return 2;
    rows[1].data = &flat;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT) return 3;
    rows[1].data = ids;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT) return 4;
    rows[1].data = NULL;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT) return 5;
    rows[1].data = cells + 2;
    if (UPDATE(0, cells) != MEO_INVALID_ARGUMENT) return 6;
    ids[1] = 2;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT) return 7;
    ids[1] = 4;
    int32_t calls = -1;
    if (meo_p4_edit_calls(ctx, &calls) || calls || !unchanged()) return 8;
    for (int action = 1; action <= 6; ++action) {
        if (UPDATE(action, &result) != (action == 6 ? MEO_EXCEPTION : MEO_FAILED) ||
            !unchanged()) return 10 + action;
    }
    meo_error saved = {0}, current = {0};
    if (meo_p4_edit_last_error(ctx, &saved) || !saved.name) return 24;
    rows[1].data = cells + 1;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT ||
        meo_p4_edit_last_error(ctx, &current) || current.name != saved.name) return 25;
    rows[1].data = cells + 2;
    pairs[1].key = pairs[0].key;
    if (UPDATE(0, &result) != MEO_INVALID_ARGUMENT ||
        meo_p4_edit_last_error(ctx, &current) || current.name != saved.name || !unchanged()) return 26;
    pairs[1].key.present = 1;
    pairs[1].key.value = 3;
    if (UPDATE(0, &result) || !updated() || meo_p4_edit_array_release_int32(ctx, &out)) return 17;
    if (meo_p4_edit_last_error(ctx, &current) || current.name) return 27;
    meo_p4_edit_struct_MaybePoint point = {1, {-1, 1, 'A'}};
    meo_i4_edit_0_1_points_view row = {&point, 1};
    meo_i4_edit_0_0_points_view grid = {&row, 1};
    point.value.labelValue = 0xd800;
    if (meo_p4_edit_points(ctx, &grid, 1) != MEO_INVALID_ARGUMENT) return 18;
    point.present = 0;
    point.value.labelValue = 'A';
    if (meo_p4_edit_points(ctx, &grid, 1) || !point.present || point.value.modeValue != 5 ||
        point.value.bitsValue != 3 || point.value.labelValue != 'Z') return 19;
    if (meo_p4_edit_clearFirst(ctx, NULL, 0) || meo_p4_edit_clearFirst(ctx, values, 0) ||
        meo_p4_edit_clearFirst(ctx, values, 2) || values[0].present || values[0].value) return 20;
    meo_i4_edit_0_1_replace_pair pair = {7, {values, 2}};
    meo_i4_edit_0_0_replace_view maps = {&pair, 1};
    if (meo_p4_edit_replace(ctx, &maps, 1) != MEO_INVALID_ARGUMENT) return 21;
    values[1].present = 1;
    values[1].value = 8;
    if (meo_p4_edit_replace(ctx, &maps, 1) != MEO_FAILED || values[0].present ||
        !values[1].present || values[1].value != 8) return 22;
    values[1].value = 6;
    if (meo_p4_edit_replace(ctx, &maps, 1) || !values[0].present || values[0].value != 6 ||
        !values[1].present || values[1].value != 8) return 23;
    return meo_p4_edit_context_destroy(ctx);
}
