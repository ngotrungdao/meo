/* Portable provider used by the same generated replacement and cleanup code. */
#include "ledger.h"
typedef struct {
    int64_t value;
    int strong;
    MbPortableListener *slots[2];
} PanelData;
struct WeakPanel { PanelData data; };
struct StrongPanel { PanelData data; };
static MbPortableListener *pending;
static int queued_slot;

static void mc_release(void *p) {
    PanelData *data = p;
    if (data->slots[0] || data->slots[1]) abort();
    counts[DESTROYED]++;
    free(p);
}
static int subscribe(PanelData *p, MbPortableListener *next) {
    counts[ATTEMPTS]++;
    mb_changed(&next->state, -1);
    if (fail == 3) { fail = 0; return 31; }
    int i = p->slots[0] ? 1 : 0;
    if (p->slots[i]) return 32;
    if (pending && queued_slot == i) counts[REUSED]++;
    if (p->strong) { next->refs++; counts[PROVIDER_REFS]++; }
    p->slots[i] = next;
    counts[OBSERVERS]++;
    return 0;
}
static void unsubscribe(PanelData *p, MbPortableListener *old) {
    int i = p->slots[0] == old ? 0 : 1;
    if (p->slots[i] != old) abort();
    p->slots[i] = NULL;
    counts[OBSERVERS]--;
    counts[DETACHED]++;
    mb_changed(&old->state, -2);
    if (p->strong) { counts[PROVIDER_REFS]--; mb_listener_drop(old); }
}
static int emit(PanelData *p) {
    MbPortableListener *q = p->slots[p->slots[0] ? 0 : 1];
    if (!q) return -30;
    mb_changed(&q->state, p->value);
    if (q->optional) { counts[PRESENT]++; return mb_reply(&q->state, q->answer); }
    counts[ABSENT]++;
    return -20;
}
static int defer_event(PanelData *p) {
    if (pending || (!p->slots[0] && !p->slots[1])) return -1;
    queued_slot = p->slots[0] ? 0 : 1;
    pending = p->slots[queued_slot];
    pending->refs++;
    counts[QUEUED]++;
    return 0;
}
int panel_late(void) {
    if (!pending) return -1;
    int before = counts[DELIVERED];
    mb_changed(&pending->state, -3);
    mb_listener_drop(pending);
    pending = NULL;
    counts[QUEUED]--;
    return counts[DELIVERED] - before;
}

#define PROVIDER(T, strong_) \
static T *mc_##T##_c_newWithValue_(int64_t n) { \
    T *p = calloc(1, sizeof *p); \
    if (p) { counts[MADE]++; p->data.value = n; p->data.strong = strong_; } \
    return p; \
} \
static int mc_##T##_attach(T *p, MbPortableListener *q) { return subscribe(&p->data, q); } \
static void mc_##T##_detach(T *p, MbPortableListener *q) { unsubscribe(&p->data, q); } \
struct MbAnswer mb_##T##_i_score(struct MbOwner_##T *box) { \
    int64_t n = box->object->data.value; \
    return (struct MbAnswer){0, !(strong_) && n == 7 ? 17 : n, 0}; \
} \
struct MbAnswer mb_##T##_i_value(struct MbOwner_##T *box) { \
    return (struct MbAnswer){0, box->object->data.value, 0}; \
} \
struct MbAnswer mb_##T##_i_setValue_(struct MbOwner_##T *box, int64_t n) { \
    box->object->data.value = n; return (struct MbAnswer){0}; \
} \
struct MbAnswer mb_##T##_i_emit(struct MbOwner_##T *box) { \
    return (struct MbAnswer){0, emit(&box->object->data), 0}; \
} \
struct MbAnswer mb_##T##_i_deferEvent(struct MbOwner_##T *box) { \
    return (struct MbAnswer){0, defer_event(&box->object->data), 0}; \
}
PROVIDER(WeakPanel, 0)
PROVIDER(StrongPanel, 1)

int panel_reference(void) {
    for (int strong = 0; strong < 2; ++strong) {
        PanelData p = {.value = 7, .strong = strong};
        counts[MADE]++;
        MbPortableListener *old = NULL;
        for (int i = 0; i < 3; i++) {
            MbPortableListener *next = mb_listener_new(strong, 42);
            if (!next || subscribe(&p, next)) abort();
            if (old) { old->state.active = 0; unsubscribe(&p, old); mb_listener_drop(old); }
            old = next;
            next->state.active = 1;
            if (emit(&p) != (strong ? 42 : -20)) abort();
            if (!i && defer_event(&p)) abort();
        }
        old->state.active = 0;
        unsubscribe(&p, old);
        mb_listener_drop(old);
        counts[DESTROYED]++;
        if (panel_late()) abort();
    }
    return 0;
}
int panel_validate(void) { return counts[ATTEMPTS] != 0; }
