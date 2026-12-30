#include "opt.h"
#include "c_export_opt_data.h"

int main(void) {
    meo_context *ctx = NULL;
    if (meo_p3_opt_abi_version() != 0x00020008 || meo_p3_opt_context_create(&ctx)) return 1;
    Pair pairs[] = {{names[0], rows[1]}, {names[1], rows[0]}, {names[3], rows[0]}};
    meo_n3_opt_meo_t6f7074_m6f7074_s4d6f6465 modes[] = {{0, 0}, {1, -1}};
    meo_n3_opt_meo_t6f7074_m6f7074_s526967687473 rights[] = {{0, 8}, {1, 3}};
    meo_n3_opt_char4 letters[] = {{0, 0xd800}, {1, 65}};
    Batch input = {{pairs, 2, 1}, {names, 3, 1}, {modes, 2, 1}, {rights, 2, 1}, {letters, 2, 1}};
    Snapshot result = {0};
#define REJECT() \
    if (meo_p3_opt_snapshot(ctx, &input, &result) != MEO_INVALID_ARGUMENT || \
        result.data || result._token) return __LINE__
    input.e_rows.length = 3;
    REJECT();
    input.e_rows.length = 2;
    input.e_tags.length = 4;
    REJECT();
    input.e_tags.length = 3;
    modes[0].present = 1;
    REJECT();
    modes[0].present = 0;
    rights[0].present = 1;
    REJECT();
    rights[0].present = 0;
    letters[0].present = 1;
    REJECT();
    letters[0].present = 0;
    if (meo_p3_opt_snapshot(ctx, &input, &result) || !result.data) return 2;
    const Batch *b = result.data;
    if (b->e_rows.length != 2 || b->e_rows.data[0].key.present ||
        !b->e_rows.data[0].value.present || !b->e_rows.data[1].key.present ||
        b->e_rows.data[1].value.present || b->e_tags.length != 3 ||
        b->e_tags.data[0].present || !b->e_tags.data[1].present ||
        b->e_modes.data[0].present || b->e_modes.data[1].value != -1 ||
        b->e_rights.data[0].present || b->e_rights.data[1].value != 3 ||
        b->e_letters.data[0].present || b->e_letters.data[1].value != 65) return 3;
    Rows out = {0};
    Names strings = {0};
    names[0].present = 1;
    if (meo_p3_opt_copy(ctx, rows, 2, names, 3, &out, &strings) != MEO_INVALID_ARGUMENT ||
        out.data || out._token || strings.data || strings._token) return 4;
    names[0].present = 0;
    if (meo_p3_opt_copy(ctx, rows, 2, names, 3, &out, &strings)) return 5;
    marks[2].value = 1;
    text[0] = 'z';
    if (out.length != 2 || out.data[0].present || out.data[0].value.v_name.data ||
        !out.data[1].present || out.data[1].value.v_name.data[0] != 'a' ||
        out.data[1].value.e_marks.length != 3 || strings.length != 3 ||
        strings.data[0].present || strings.data[0].value.length ||
        !strings.data[1].present || strings.data[1].value.length ||
        strings.data[2].value.length != 3 || strings.data[2].value.data[0] != 'a' ||
        strings.data[2].value.data[1] || b->e_rows.data[0].value.value.e_marks.data[2].value != -5)
        return 6;
    const meo_n3_opt_int32 *items = out.data[1].value.e_marks.data;
    if (!items[0].present || items[0].value || items[1].present || items[1].value ||
        !items[2].present || items[2].value != -5) return 7;
    return release_names(ctx, &strings) || release_batch(ctx, &result) ||
           release_rows(ctx, &out) || meo_p3_opt_context_destroy(ctx);
}
