#include "values.h"
#include "c_export_values_data.h"
#include <string.h>

int main(void) {
    meo_context *ctx = NULL;
    if (meo_p6_values_abi_version() != UINT32_C(0x00020007) ||
        meo_p6_values_context_create(&ctx)) return 1;
    int16_t state = 0;
    uint64_t bits = 0;
    if (meo_p6_values_state(ctx, -3, &state) || state != -3 ||
        meo_p6_values_state(ctx, 2, &state) != MEO_INVALID_ARGUMENT || state != -3 ||
        meo_p6_values_accessBits(ctx, RIGHTS, &bits) || bits != RIGHTS ||
        meo_p6_values_accessBits(ctx, 2, &bits) != MEO_INVALID_ARGUMENT || bits != RIGHTS) return 2;
    Metrics m = {0};
    if (meo_p6_values_metrics(ctx, student.metricsValue, &m) || !m.age.present || m.age.value ||
        m.score.present || m.score.value || !m.active.present || m.active.value ||
        m.letter.present || m.letter.value || m.stateValue != -3 || m.access != RIGHTS) return 3;
    m.letter.present = 1;
    m.letter.value = 0xd800;
    if (meo_p6_values_metrics(ctx, m, &m) != MEO_INVALID_ARGUMENT || m.letter.value != 0xd800)
        return 4;
    Pair pair = {keys[0], student};
    School input = {{&student, 1, 1}, {&pair, 1, 1}, {keys, 1, 1}};
    Snapshot result = {0};
#define REJECT() \
    if (meo_p6_values_snapshot(ctx, &input, &result) != MEO_INVALID_ARGUMENT || \
        result.data || result._token) return __LINE__
    pair.value.metricsValue.stateValue = 0;
    REJECT();
    pair.value.metricsValue.stateValue = 7;
    pair.value.metricsValue.access = 4;
    REJECT();
    pair.value.metricsValue.access = RIGHTS;
    pair.value.scores.length = 2;
    REJECT();
    pair.value.scores.length = 1;
    input.keys.length = 2;
    REJECT();
    input.keys.length = 1;
    if (meo_p6_values_snapshot(ctx, &input, &result) || !result.data) return 5;
    Students list = {0};
    if (meo_p6_values_copyStudents(ctx, &student, 1, &list) || list.length != 1 ||
        list.element_size != sizeof(Student) || list.data[0].scores.length != 2 ||
        list.data[0].scores.data[1] != 42 || list.data[0].metricsValue.stateValue != -3 ||
        !list.data[0].rankValue.present || list.data[0].rankValue.value) return 6;
    scores[0] = 100;
    name[0] = 'Z';
    const School *school = result.data;
    if (memcmp(school->students.data[0].nameValue.data, "Ada", 3) ||
        memcmp(school->keys.data[0].textValue2.data, "Ada", 3) ||
        memcmp(school->directoryChild.data[0].key.textValue2.data, "Ada", 3) ||
        school->directoryChild.data[0].value.metricsValue.stateValue != 7 ||
        school->directoryChild.data[0].value.scores.data[0] != 3 ||
        list.data[0].scores.data[0] != 3 || release_snapshot(ctx, &result) ||
        release_students(ctx, &list)) return 7;
    Student rows[] = {student, student};
    rows[0].scores.data = rows[1].scores.data = NULL;
    rows[0].scores.length = rows[1].scores.length = 0;
    rows[0].scores.present = 0;
    rows[0].rankValue.present = 0;
    rows[0].rankValue.value = 99;
    if (meo_p6_values_copyStudents(ctx, rows, 2, &list) || list.length != 2 ||
        list.data[0].scores.present || list.data[0].scores.data || list.data[0].scores.length ||
        list.data[0].rankValue.present || list.data[0].rankValue.value != 99 ||
        !list.data[1].scores.present || list.data[1].scores.length != 1 ||
        list.data[1].scores.data[0] != 42 || release_students(ctx, &list)) return 8;
    return meo_p6_values_context_destroy(ctx);
}
