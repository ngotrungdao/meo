#include "opt.h"
#include "c_export_opt_data.h"

int main(void) {
    meo_context *ctx = NULL;
    if (meo_p3_opt_abi_version() != 0x00020007 || meo_p3_opt_context_create(&ctx)) return 1;
    Pair pairs[] = {{names[0], rows[1]}, {names[1], rows[0]}, {names[3], rows[0]}};
    meo_p3_opt_struct_MaybeMode modes[] = {{0, 0}, {1, -1}};
    meo_p3_opt_struct_MaybeRights rights[] = {{0, 8}, {1, 3}};
    meo_p3_opt_struct_MaybeChar4 letters[] = {{0, 0xd800}, {1, 65}};
    Batch input = {{pairs, 2, 1}, {names, 3, 1}, {modes, 2, 1}, {rights, 2, 1}, {letters, 2, 1}};
    Snapshot result = {0};
#define REJECT() \
    if (meo_p3_opt_snapshot(ctx, &input, &result) != MEO_INVALID_ARGUMENT || \
        result.data || result._token) return __LINE__
    input.rows.length = 3;
    REJECT();
    input.rows.length = 2;
    input.tagsChild.length = 4;
    REJECT();
    input.tagsChild.length = 3;
    modes[0].present = 1;
    REJECT();
    modes[0].present = 0;
    modes[0].value = -1;
    rights[0].present = 1;
    REJECT();
    rights[0].present = 0;
    rights[0].value = 0;
    letters[0].present = 1;
    REJECT();
    letters[0].present = 0;
    letters[0].value = 0;
    if (meo_p3_opt_snapshot(ctx, &input, &result) || !result.data) return 2;
    const Batch *b = result.data;
    if (b->rows.length != 2 || b->rows.data[0].key.present ||
        !b->rows.data[0].value.present || !b->rows.data[1].key.present ||
        b->rows.data[1].value.present || b->tagsChild.length != 3 ||
        b->tagsChild.data[0].present || !b->tagsChild.data[1].present ||
        b->modes.data[0].present || b->modes.data[1].value != -1 ||
        b->rights.data[0].present || b->rights.data[1].value != 3 ||
        b->lettersChild.data[0].present || b->lettersChild.data[1].value != 65) return 3;
    Rows out = {0};
    Names strings = {0};
    names[0].present = 1;
    names[0].value.length = 1;
    if (meo_p3_opt_duplicateItem(ctx, rows, 2, names, 3, &out, &strings) != MEO_INVALID_ARGUMENT ||
        out.data || out._token || strings.data || strings._token) return 4;
    names[0].present = 0;
    names[0].value.length = 0;
    if (meo_p3_opt_duplicateItem(ctx, rows, 2, names, 3, &out, &strings)) return 5;
    marks[2].value = 1;
    text[0] = 'z';
    if (out.length != 2 || out.data[0].present || out.data[0].value.nameValue.data ||
        !out.data[1].present || out.data[1].value.nameValue.data[0] != 'a' ||
        out.data[1].value.marks.length != 3 || strings.length != 3 ||
        strings.data[0].present || strings.data[0].value.length ||
        !strings.data[1].present || strings.data[1].value.length ||
        strings.data[2].value.length != 3 || strings.data[2].value.data[0] != 'a' ||
        strings.data[2].value.data[1] || b->rows.data[0].value.value.marks.data[2].value != -5)
        return 6;
    const meo_p3_opt_struct_MaybeInt32 *items = out.data[1].value.marks.data;
    if (!items[0].present || items[0].value || items[1].present || items[1].value ||
        !items[2].present || items[2].value != -5) return 7;
    return release_names(ctx, &strings) || release_batch(ctx, &result) ||
           release_rows(ctx, &out) || meo_p3_opt_context_destroy(ctx);
}
