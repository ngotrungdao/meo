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
    if (meo_p6_values_metrics(ctx, student.v_metrics, &m) || !m.v_age.present || m.v_age.value ||
        m.v_score.present || m.v_score.value || !m.v_active.present || m.v_active.value ||
        m.v_letter.present || m.v_letter.value || m.v_state != -3 || m.v_access != RIGHTS) return 3;
    m.v_letter.present = 1;
    m.v_letter.value = 0xd800;
    if (meo_p6_values_metrics(ctx, m, &m) != MEO_INVALID_ARGUMENT || m.v_letter.value != 0xd800)
        return 4;
    Pair pair = {keys[0], student};
    School input = {{&student, 1, 1}, {&pair, 1, 1}, {keys, 1, 1}};
    Snapshot result = {0};
#define REJECT() \
    if (meo_p6_values_snapshot(ctx, &input, &result) != MEO_INVALID_ARGUMENT || \
        result.data || result._token) return __LINE__
    pair.value.v_metrics.v_state = 0;
    REJECT();
    pair.value.v_metrics.v_state = 7;
    pair.value.v_metrics.v_access = 4;
    REJECT();
    pair.value.v_metrics.v_access = RIGHTS;
    pair.value.e_scores.length = 2;
    REJECT();
    pair.value.e_scores.length = 1;
    input.e_keys.length = 2;
    REJECT();
    input.e_keys.length = 1;
    if (meo_p6_values_snapshot(ctx, &input, &result) || !result.data) return 5;
    Students list = {0};
    if (meo_p6_values_copyStudents(ctx, &student, 1, &list) || list.length != 1 ||
        list.element_size != sizeof(Student) || list.data[0].e_scores.length != 2 ||
        list.data[0].e_scores.data[1] != 42 || list.data[0].v_metrics.v_state != -3 ||
        !list.data[0].v_rank.present || list.data[0].v_rank.value) return 6;
    scores[0] = 100;
    name[0] = 'Z';
    const School *school = result.data;
    if (memcmp(school->e_students.data[0].v_name.data, "Ada", 3) ||
        memcmp(school->e_keys.data[0].v_text.data, "Ada", 3) ||
        memcmp(school->e_directory.data[0].key.v_text.data, "Ada", 3) ||
        school->e_directory.data[0].value.v_metrics.v_state != 7 ||
        school->e_directory.data[0].value.e_scores.data[0] != 3 ||
        list.data[0].e_scores.data[0] != 3 || release_snapshot(ctx, &result) ||
        release_students(ctx, &list)) return 7;
    Student rows[] = {student, student};
    rows[0].e_scores.data = rows[1].e_scores.data = NULL;
    rows[0].e_scores.length = rows[1].e_scores.length = 0;
    rows[0].e_scores.present = 0;
    rows[0].v_rank.present = 0;
    rows[0].v_rank.value = 99;
    if (meo_p6_values_copyStudents(ctx, rows, 2, &list) || list.length != 2 ||
        list.data[0].e_scores.present || list.data[0].e_scores.data || list.data[0].e_scores.length ||
        list.data[0].v_rank.present || list.data[0].v_rank.value ||
        !list.data[1].e_scores.present || list.data[1].e_scores.length != 1 ||
        list.data[1].e_scores.data[0] != 42 || release_students(ctx, &list)) return 8;
    return meo_p6_values_context_destroy(ctx);
}
