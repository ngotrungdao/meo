#include "box.h"
#include <string.h>

typedef meo_t626f78_m626f78_s426f78_owned Owned;
typedef meo_t626f78_m626f78_s426f78_f6d61704368696c64_0_pair Pair;
#define release_box meo_p3_box_struct_release_meo_t626f78_m626f78_s426f78
#define release_label meo_p3_box_struct_release_meo_t626f78_m626f78_s4c6162656c

int main(void) {
    meo_context *ctx = NULL, *other = NULL;
    if (meo_p3_box_abi_version() != UINT32_C(0x00020006) ||
        meo_p3_box_context_create(&ctx) || meo_p3_box_context_create(&other)) return 1;
    unsigned char text[] = {'a', 0, 'b'}, key[] = "key";
    int64_t ids[] = {5, 5};
    Pair entries[] = {{{key, 3}, {ids, 1}}, {{key, 3}, {NULL, 0}}};
    meo_string_view names[] = {{text, 3}};
    meo_p3_box_struct_Box input = {8, {{text, 3}, 'A'}, {names, 1, 1}, {entries, 1, 1}};
    Owned result = {0};
    meo_p3_box_array_int32 counts = {0};
#define REJECT() \
    if (meo_p3_box_update(ctx, &input, &counts, &result) != MEO_INVALID_ARGUMENT || \
        result.data || result._token || counts.data || counts._token) return __LINE__
    input.names.present = 0;
    REJECT();
    input.names.present = 1;
    input.mapChild.length = 2;
    REJECT();
    input.mapChild.length = 1;
    entries[0].value.length = 2;
    REJECT();
    entries[0].value.length = 1;
    input.labelValue.mark = 0xd800;
    REJECT();
    input.labelValue.mark = 'A';
    input.labelValue.textValue2.length = SIZE_MAX;
    REJECT();
    input.labelValue.textValue2.length = 3;
    text[0] = 0xff;
    REJECT();
    text[0] = 'a';
    if (meo_p3_box_broken(ctx, input, &result) != MEO_EXCEPTION || result.data || result._token) return 2;
    if (meo_p3_box_update(ctx, &input, &counts, &result) || !result.data ||
        counts.length != 1 || counts.data[0] != 7 || meo_p3_box_array_release_int32(ctx, &counts)) return 3;
    text[0] = 'z';
    ids[0] = 0;
    const meo_p3_box_struct_Box *box = result.data;
    if (box->idValue != 9 || input.idValue != 8 || box->labelValue.textValue2.length != 3 ||
        memcmp(box->labelValue.textValue2.data, "a\0b", 3) || box->labelValue.mark != 'A' ||
        !box->names.present || box->names.length != 2 ||
        memcmp(box->names.data[0].data, "a\0b", 3) || memcmp(box->names.data[1].data, "new", 3) ||
        !box->mapChild.present || box->mapChild.length != 1 || box->mapChild.data[0].value.length != 2 ||
        box->mapChild.data[0].value.data[0] != 5 || box->mapChild.data[0].value.data[1] != 42) return 4;
    Owned stale = result;
    meo_t626f78_m626f78_s4c6162656c_owned wrong = {0};
    memcpy(&wrong, &result, sizeof(wrong));
    if (meo_p3_box_context_destroy(ctx) != MEO_BUSY ||
        meo_p3_box_echo(ctx, input, &result) != MEO_INVALID_ARGUMENT || result.data != box ||
        release_box(other, &result) != MEO_INVALID_ARGUMENT ||
        release_label(ctx, &wrong) != MEO_INVALID_ARGUMENT ||
        release_box(ctx, &result) || result.data || result._token ||
        release_box(ctx, &stale) != MEO_INVALID_ARGUMENT) return 5;
    input.names.data = NULL;
    input.names.length = 0;
    input.mapChild.data = NULL;
    input.mapChild.length = 0;
    input.mapChild.present = 0;
    if (meo_p3_box_echo(ctx, input, &result) || !result.data->names.present ||
        result.data->names.length || result.data->names.data || result.data->mapChild.present ||
        result.data->mapChild.data || result.data->mapChild.length || release_box(ctx, &result)) return 6;
    meo_t626f78_m626f78_s4c6162656c_owned label = {0};
    if (meo_p3_box_label(ctx, input.labelValue, &label) || !label.data ||
        label.data->textValue2.length != 3 || label.data->textValue2.data[0] != 'z') return 7;
    if (meo_p3_box_fatal(ctx, input, &result) != MEO_FATAL || result.data || result._token ||
        release_label(ctx, &label) || label.data || label._token) return 8;
    return meo_p3_box_context_destroy(ctx) || meo_p3_box_context_destroy(other);
}
