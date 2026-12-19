#include "stage.h"

int main(void) {
    vo4_context *context = 0;
    vo4_t7374616765_m7374616765_s426f78 box = {3};
    int32_t result = -1;
    int32_t values[] = {2, 4};
    int32_t left[] = {7}, right[] = {9};
    vo4_t7374616765_m7374616765_s426f78 items[] = {{11}};
    int64_t total = -1;
    if (vo4_p5_stage_context_create(&context) != VO4_OK) return 1;
    if (vo4_p5_stage_caught(context, &box, &result) != VO4_OK ||
        result != 43 || box.v_value != 43) return 2;
    if (vo4_p5_stage_caught_nested(context, &box, &result) != VO4_OK ||
        result != 44 || box.v_value != 44) return 3;
    if (vo4_p5_stage_uncaught(context, &box, &result) != VO4_EXCEPTION ||
        box.v_value != 44 || result != 44) return 4;
    if (vo4_p5_stage_sum_array(context, values, 2, &total) != VO4_OK || total != 6) return 5;
    if (vo4_p5_stage_update_array(context, values, 2, &result) != VO4_OK ||
        result != 5 || values[0] != 5 || values[1] != 4) return 6;
    if (vo4_p5_stage_update_two_arrays(context, left, 1, right, 1, &result) != VO4_OK ||
        result != 3 || left[0] != 8 || right[0] != 11) return 12;
    if (vo4_p5_stage_fail_array(context, values, 2, &result) != VO4_EXCEPTION ||
        values[0] != 5 || result != 3) return 7;
    if (vo4_p5_stage_catch_array(context, values, 2, &result) != VO4_OK ||
        values[0] != 20 || result != 20) return 8;
    if (vo4_p5_stage_update_struct_array(context, items, 1, &result) != VO4_OK ||
        result != 18 || items[0].v_value != 18) return 9;
    if (vo4_p5_stage_local_caught(context, &result) != VO4_OK || result != 43) return 10;
    if (vo4_p5_stage_context_destroy(context) != VO4_OK) return 11;
    return 0;
}
