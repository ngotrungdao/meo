static int32_t cells[] = {1, 2, 3};
static meo_i4_edit_0_0_update_view rows[] = {{cells, 2}, {cells + 2, 1}, {NULL, 0}};
static meo_p4_edit_struct_MaybeInt32 values[] = {{0, 99}, {1, 5}};
static meo_i4_edit_1_0_update_pair groups[] = {{7, {values, 2}}};
static int32_t ids[] = {2, 4};
static meo_i4_edit_3_0_update_pair pairs[] = {{{0, 0}, 12}, {{1, 3}, 44}};
static int32_t flat = 55, result = -1;
static meo_p4_edit_array_int32 out;

#define UPDATE(action, slot) meo_p4_edit_update(ctx, rows, 3, groups, 1, ids, 2, pairs, 2, \
                                                &flat, 1, &out, action, slot)

static int unchanged(void) {
    return cells[0] == 1 && cells[1] == 2 && cells[2] == 3 &&
           !values[0].present && values[0].value == 99 && values[1].present && values[1].value == 5 &&
           ids[0] == 2 && ids[1] == 4 && pairs[0].value == 12 && pairs[1].value == 44 &&
           flat == 55 && result == -1 && !out.data && !out.length && !out.element_size && !out._token;
}

static int updated(void) {
    return cells[0] == 42 && cells[1] == 2 && cells[2] == 3 &&
           rows[0].data == cells && rows[0].length == 2 && !rows[2].data && !rows[2].length &&
           groups[0].key == 7 && groups[0].value.data == values &&
           values[0].present && !values[0].value && !values[1].present && !values[1].value &&
           ids[0] == 4 && ids[1] == 9 && !pairs[0].key.present && pairs[0].key.value == 0 &&
           pairs[0].value == 88 && pairs[1].value == 44 && flat == 66 && result == 123 &&
           out.length == 1 && out.data[0] == 77;
}
