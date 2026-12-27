#include "bindings.h"
#include <assert.h>
#include <stdio.h>

enum { TOTAL = 16 };
static void read_counts(int *out) {
    for (int i = 0; i < TOTAL; ++i) out[i] = panel_count(i);
}
static void clean(void) {
    assert(panel_count(0) == panel_count(1) && panel_count(2) == panel_count(3));
    assert(!panel_count(4) && !panel_count(5) && !panel_count(6));
    assert(!panel_count(13) && !panel_count(14));
}

#define EXERCISE(T, retained, expected) do { \
    struct MbOwner_##T *box = NULL; \
    assert(!mb_##T##_c_newWithValue_(3, &box) && box); \
    assert(!mb_##T##_i_setValue_(box, 7).status); \
    struct MbAnswer getter = mb_##T##_i_value(box), score = mb_##T##_i_score(box); \
    assert(!getter.status && getter.integer == 7 && !score.status && score.integer == (retained ? 7 : 17)); \
    for (int i = 0; i < 3; ++i) { \
        assert(!mb_##T##_i_install_(box)); \
        assert(panel_count(4) == 1 && panel_count(5) == retained); \
        struct MbAnswer answer = mb_##T##_i_emit(box); \
        assert(!answer.status && answer.integer == expected); \
        if (!i) assert(!mb_##T##_i_deferEvent(box).integer); \
    } \
    assert(!mb_release_##T(box) && !panel_count(4) && !panel_count(5)); \
    assert(!panel_late()); \
    clean(); \
} while (0)

#define FAILURES(T, retained, expected) do { \
    struct MbOwner_##T *box = NULL; \
    assert(mb_##T##_i_install_(NULL) == -1); \
    panel_fail(1); \
    assert(mb_##T##_c_newWithValue_(7, &box) == -9 && !box); \
    panel_fail(4); \
    assert(mb_##T##_c_newWithValue_(7, &box) == -9 && !box); \
    clean(); \
    assert(!mb_##T##_c_newWithValue_(7, &box)); \
    for (int active = 0; active < 2; active++) { \
        int before = panel_count(15); \
        panel_fail(2); \
        assert(mb_##T##_i_install_(box) == -9 && panel_count(15) == before); \
        panel_fail(3); \
        assert(mb_##T##_i_install_(box) == 31 && panel_count(15) == before + 1); \
        assert(panel_count(4) == active && panel_count(5) == active * retained); \
        assert(panel_count(2) - panel_count(3) == active); \
        assert(mb_##T##_i_emit(box).integer == (active ? expected : -30)); \
        assert(!mb_##T##_i_install_(box)); \
    } \
    assert(!mb_##T##_i_remove_(box) && !mb_##T##_i_remove_(box)); \
    assert(!mb_release_##T(box)); \
    clean(); \
} while (0)

int main(void) {
    int reference[TOTAL], generated[TOTAL];
    int status = panel_validate();
    if (status) {
        fprintf(stderr, "native validation failed at step %d\n", status);
        return 1;
    }
    assert(!panel_reference());
    clean();
    read_counts(reference);
    EXERCISE(WeakPanel, 0, -20);
    EXERCISE(StrongPanel, 1, 42);
    read_counts(generated);
    for (int i = 0; i < TOTAL; ++i) {
        generated[i] -= reference[i];
        assert(reference[i] == generated[i]);
    }
    assert(reference[2] == 6 && reference[7] == 6 && reference[8] == 14 && reference[11] == 2);
    FAILURES(WeakPanel, 0, -20);
    FAILURES(StrongPanel, 1, 42);
    struct MbOwner_StrongPanel *owner = NULL, *replacement = NULL;
    assert(!mb_StrongPanel_c_newWithValue_(7, &owner));
    assert(!mb_StrongPanel_i_install_(owner));
#ifdef __APPLE__
    panel_fail(5);
    assert(mb_StrongPanel_i_install_(owner) == -4 && panel_count(4) == 1);
    assert(mb_StrongPanel_i_emit(owner).integer == 42);
#endif
    assert(!mb_StrongPanel_i_deferEvent(owner).integer);
    assert(!mb_release_StrongPanel(owner));
    assert(!mb_StrongPanel_c_newWithValue_(7, &replacement));
    assert(!mb_StrongPanel_i_install_(replacement));
    assert(!panel_late() && mb_StrongPanel_i_emit(replacement).integer == 42);
    assert(!mb_release_StrongPanel(replacement));
    clean();
    for (int i = 0; i < TOTAL; i++) printf("%d ", reference[i]);
    for (int i = 0; i < TOTAL; i++) printf("%d ", generated[i]);
    for (int i = 0; i < TOTAL; i++) printf("%d ", panel_count(i));
    puts("");
    return 0;
}
