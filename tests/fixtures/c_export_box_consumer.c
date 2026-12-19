#include "box.h"
#include <string.h>

typedef vo4_t626f78_m626f78_s426f78_owned Owned;
typedef vo4_t626f78_m626f78_s426f78_f655f6d6170_0_pair Pair;
#define release_box vo4_p3_box_struct_release_vo4_t626f78_m626f78_s426f78
#define release_label vo4_p3_box_struct_release_vo4_t626f78_m626f78_s4c6162656c

int main(void) {
    vo4_context *ctx = NULL, *other = NULL;
    if (vo4_p3_box_abi_version() != UINT32_C(0x00020006) ||
        vo4_p3_box_context_create(&ctx) || vo4_p3_box_context_create(&other)) return 1;
    unsigned char text[] = {'a', 0, 'b'}, key[] = "key";
    int64_t ids[] = {5, 5};
    Pair entries[] = {{{key, 3}, {ids, 1}}, {{key, 3}, {NULL, 0}}};
    vo4_string_view names[] = {{text, 3}};
    vo4_p3_box_struct_Box input = {8, {{text, 3}, 'A'}, {names, 1, 1}, {entries, 1, 1}};
    Owned result = {0};
    vo4_p3_box_array_int32 counts = {0};
#define REJECT() \
    if (vo4_p3_box_update(ctx, &input, &counts, &result) != VO4_INVALID_ARGUMENT || \
        result.data || result._token || counts.data || counts._token) return __LINE__
    input.e_names.present = 0;
    REJECT();
    input.e_names.present = 1;
    input.e_map.length = 2;
    REJECT();
    input.e_map.length = 1;
    entries[0].value.length = 2;
    REJECT();
    entries[0].value.length = 1;
    input.v_label.v_mark = 0xd800;
    REJECT();
    input.v_label.v_mark = 'A';
    input.v_label.v_text.length = SIZE_MAX;
    REJECT();
    input.v_label.v_text.length = 3;
    text[0] = 0xff;
    REJECT();
    text[0] = 'a';
    if (vo4_p3_box_broken(ctx, input, &result) != VO4_EXCEPTION || result.data || result._token) return 2;
    if (vo4_p3_box_update(ctx, &input, &counts, &result) || !result.data ||
        counts.length != 1 || counts.data[0] != 7 || vo4_p3_box_array_release_int32(ctx, &counts)) return 3;
    text[0] = 'z';
    ids[0] = 0;
    const vo4_p3_box_struct_Box *box = result.data;
    if (box->v_id != 9 || input.v_id != 8 || box->v_label.v_text.length != 3 ||
        memcmp(box->v_label.v_text.data, "a\0b", 3) || box->v_label.v_mark != 'A' ||
        !box->e_names.present || box->e_names.length != 2 ||
        memcmp(box->e_names.data[0].data, "a\0b", 3) || memcmp(box->e_names.data[1].data, "new", 3) ||
        !box->e_map.present || box->e_map.length != 1 || box->e_map.data[0].value.length != 2 ||
        box->e_map.data[0].value.data[0] != 5 || box->e_map.data[0].value.data[1] != 42) return 4;
    Owned stale = result;
    vo4_t626f78_m626f78_s4c6162656c_owned wrong = {0};
    memcpy(&wrong, &result, sizeof(wrong));
    if (vo4_p3_box_context_destroy(ctx) != VO4_BUSY ||
        vo4_p3_box_echo(ctx, input, &result) != VO4_INVALID_ARGUMENT || result.data != box ||
        release_box(other, &result) != VO4_INVALID_ARGUMENT ||
        release_label(ctx, &wrong) != VO4_INVALID_ARGUMENT ||
        release_box(ctx, &result) || result.data || result._token ||
        release_box(ctx, &stale) != VO4_INVALID_ARGUMENT) return 5;
    input.e_names.data = NULL;
    input.e_names.length = 0;
    input.e_map.data = NULL;
    input.e_map.length = 0;
    input.e_map.present = 0;
    if (vo4_p3_box_echo(ctx, input, &result) || !result.data->e_names.present ||
        result.data->e_names.length || result.data->e_names.data || result.data->e_map.present ||
        result.data->e_map.data || result.data->e_map.length || release_box(ctx, &result)) return 6;
    vo4_t626f78_m626f78_s4c6162656c_owned label = {0};
    if (vo4_p3_box_label(ctx, input.v_label, &label) || !label.data ||
        label.data->v_text.length != 3 || label.data->v_text.data[0] != 'z') return 7;
    if (vo4_p3_box_fatal(ctx, input, &result) != VO4_FATAL || result.data || result._token ||
        release_label(ctx, &label) || label.data || label._token) return 8;
    return vo4_p3_box_context_destroy(ctx) || vo4_p3_box_context_destroy(other);
}
