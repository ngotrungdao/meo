/* Validate acquire/rollback and display barriers with the real vendor. */
#include "lvgl.h"
#include "tree.h"
#include <assert.h>
#ifdef NDEBUG
#error The lifetime ledger requires active assertions
#endif
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int persistent, stop_at, stage, fail_at, attempts, acks, clicks, stop_in_flush, sequence;
static int ready_count, reject_click, scratch_peak;
static void got(void *ctx, const struct Click *event) {
    assert(event->code == LV_EVENT_CLICKED && event->generation > 0);
    ++clicks;
}
static void closed(void *ctx) {
    assert(treeBalanced());
    if (stop_in_flush) {
        assert(sequence == 3);
        sequence = 4;
    }
    ++acks;
}
static void request(struct Session *);
static void final_read(struct Session *);
static void ready(lv_display_t *);
static int checkpoint(int id) { stage = id; return id != stop_at; }
static void *allocate(size_t bytes) {
    if (++attempts == fail_at || (persistent && fail_at && attempts > fail_at)) return NULL;
    return calloc(1, bytes);
}
static void *observed_malloc(size_t n);
static void *observed_realloc(void *ptr, size_t n);

#define TREE_PROBE
#define SCRATCH_USED(n) do { if ((n) > scratch_peak) scratch_peak = (n); } while (0)
#define STAGE(id) checkpoint(id)
#define ALLOC(bytes) allocate(bytes)
#define DURING_FLUSH(s) request(s)
#define BEFORE_READY(s) final_read(s)
#define lv_display_flush_ready ready
#define tree_malloc observed_malloc
#define tree_realloc observed_realloc
#include "provider.c"
#undef tree_malloc
#undef tree_realloc
#undef lv_display_flush_ready

void *tree_malloc(size_t);
void *tree_realloc(void *, size_t);
static void *observed_malloc(size_t n) {
    assert(!owner->stopping && !owner->retiring);
    if (reject_click && stage == 8) {
        reject_click = 0;
        return NULL; /* Real lv_event_add descriptor allocation. */
    }
    return tree_malloc(n);
}
static void *observed_realloc(void *ptr, size_t n) {
    assert(!owner->stopping && !owner->retiring);
    return tree_realloc(ptr, n);
}
static void request(struct Session *s) {
    assert(live.flushes == 1 && s->pumping && s->flushing);
    if (stop_in_flush) {
        assert(sequence == 0);
        sequence = 1;
        treeStop(s, closed, NULL);
        assert(owner == s && s->stopping && live.buffers && live.displays && sequence == 1);
        s->draw[W * H - 1] = 0xf800;
    }
}
static void final_read(struct Session *s) {
    if (stop_in_flush) {
        assert(sequence == 1 && s->rgb[sizeof s->rgb - 3] == 255 && s->rgb[sizeof s->rgb - 1] == 0);
        sequence = 2;
    }
}
static void ready(lv_display_t *display) {
    if (stop_in_flush) {
        assert(sequence == 2);
        sequence = 3;
    }
    ++ready_count;
    lv_display_flush_ready(display);
}

static void rollback(void) {
    for (persistent = 0; persistent <= 1; ++persistent) {
        for (fail_at = 1; fail_at <= 2; ++fail_at) {
            attempts = 0;
            assert(!treeStart(got, NULL) && treeBalanced() && attempts == fail_at);
        }
    }
    fail_at = 0;
    for (stop_at = 1; stop_at <= 10; ++stop_at) {
        stage = 0;
        struct Session *s = treeStart(got, NULL);
        if (stop_at <= 5) assert(!s);
        else {
            assert(s && !treeBuild() && !live.objects && !live.registrations);
            treeStop(s, closed, NULL);
        }
        assert(stage == stop_at && treeBalanced());
    }
    stop_at = 0;
    struct Session *s = treeStart(got, NULL);
    reject_click = 1;
    assert(s && !treeBuild() && !reject_click && !live.objects && !live.registrations);
    assert(treeBuild() > 0);
    treeStop(s, closed, NULL);
    assert(treeBalanced());
}

static void settle(void) {
    for (int n = 0; n < 8; ++n) assert(treeTick(0, 0, 0) >= 0);
}

static void replace(void) {
    struct Session *s = treeStart(got, NULL);
    assert(s && !treeStart(got, NULL) && treeTick(-1, 0, 0) < 0);
    lv_obj_t *original = s->original;
    lv_indev_t *input = s->input;
    uintptr_t address[4];
    meo_tree_key old[4];
    int reuse = 0;
    static unsigned char before[W * H * 3];
    for (int n = 0; n < 4; ++n) {
        int key = treeBuild();
        assert(key == n + 1 && !treeBuild() && live.objects == 3 && live.registrations == 4);
        address[n] = (uintptr_t)object(BUTTON);
        old[n] = s->keys[BUTTON];
        for (int prev = 0; prev < n; ++prev) {
            if (address[n] == address[prev]) ++reuse;
            assert(!meo_tree_lookup(&s->registry, BUTTON, old[prev]));
            assert(!treeCurrent(s, old[prev].slot, old[prev].generation));
            assert(!treeLabel(prev + 1, "bad") && !treeDelete(prev + 1));
        }
        char local[] = "0";
        assert(treeLabel(key, local));
        local[0] = '9';
        settle();
        assert(!strcmp(lv_label_get_text(object(LABEL)), "0"));
        assert(lv_obj_get_width(object(BUTTON)) == 96 && lv_obj_get_height(object(BUTTON)) == 48);
        memcpy(before, s->rgb, sizeof before);
        assert(treeTick(160, 120, 1) > 0 && treeTick(160, 120, 0) > 0);
        assert(clicks == n + 1 && treeLabel(key, "1"));
        settle();
        int changed = 0;
        for (int y = 111; y < 129; ++y)
            for (int x = 152; x < 168; ++x) {
                int at = 3 * (y * W + x);
                if (memcmp(before + at, s->rgb + at, 3)) ++changed;
            }
        assert(changed && treeDelete(key) && !treeDelete(key));
        assert(s->input == input && ui_original(s->display) == original);
    }
    assert(reuse && ready_count == s->frames);
    treeStop(s, closed, NULL);
    assert(treeBalanced());
    printf("reuse=%d clicks=%d ", reuse, clicks);
}

int main(void) {
    rollback();
    replace();
    struct Session *s = treeStart(got, NULL);
    assert(s && treeBuild());
    stop_in_flush = 1;
    assert(treeTick(0, 0, 0) == -1);
    assert(sequence == 4 && acks == 8 && scratch_peak > 0 && treeBalanced());
    printf("ready=%d acks=%d scratch=%d live=0\n", ready_count, acks, scratch_peak);
    return 0;
}
