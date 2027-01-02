#include "stage.h"

int main(void) {
    meo_context *context = 0;
    meo_t7374616765_m7374616765_s426f78 box = {3};
    int32_t result = -1;
    int32_t values[] = {2, 4};
    int32_t left[] = {7}, right[] = {9};
    meo_t7374616765_m7374616765_s426f78 items[] = {{11}};
    int64_t total = -1;
    if (meo_p5_stage_context_create(&context) != MEO_OK) return 1;
    if (meo_p5_stage_caught(context, &box, &result) != MEO_OK ||
        result != 43 || box.valueData != 43) return 2;
    if (meo_p5_stage_caught_nested(context, &box, &result) != MEO_OK ||
        result != 44 || box.valueData != 44) return 3;
    if (meo_p5_stage_uncaught(context, &box, &result) != MEO_EXCEPTION ||
        box.valueData != 44 || result != 44) return 4;
    if (meo_p5_stage_sum_array(context, values, 2, &total) != MEO_OK || total != 6) return 5;
    if (meo_p5_stage_update_array(context, values, 2, &result) != MEO_OK ||
        result != 5 || values[0] != 5 || values[1] != 4) return 6;
    if (meo_p5_stage_update_two_arrays(context, left, 1, right, 1, &result) != MEO_OK ||
        result != 3 || left[0] != 8 || right[0] != 11) return 12;
    if (meo_p5_stage_fail_array(context, values, 2, &result) != MEO_EXCEPTION ||
        values[0] != 5 || result != 3) return 7;
    if (meo_p5_stage_catch_array(context, values, 2, &result) != MEO_OK ||
        values[0] != 20 || result != 20) return 8;
    if (meo_p5_stage_update_struct_array(context, items, 1, &result) != MEO_OK ||
        result != 18 || items[0].valueData != 18) return 9;
    if (meo_p5_stage_local_caught(context, &result) != MEO_OK || result != 43) return 10;
    if (meo_p5_stage_context_destroy(context) != MEO_OK) return 11;
    return 0;
}
