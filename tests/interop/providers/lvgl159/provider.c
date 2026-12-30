/* Private, synchronous provider. The generated entry-thread subscription is
   the sole owner of a session. LVGL itself owns each screen's descendants. */
#include "tree.h"
#include "registry.h"
#include "lvgl.h"
#include "calls.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(LV_USE_OS == LV_OS_NONE && LV_USE_DRAW_SW && LV_DRAW_SW_DRAW_UNIT_CNT == 1,
               "expected synchronous software drawing");
_Static_assert(LV_COLOR_FORMAT_DEFAULT == LV_COLOR_FORMAT_RGB565, "expected RGB565");
enum { W = 320, H = 240, SCREEN = 1, BUTTON = 2, LABEL = 3 };

/* lv_screen_load installs temporary deletion observers on both screens.
   During teardown only these embedded, aligned slots may satisfy new requests. */
enum { SCRATCH_COUNT = 16, SCRATCH_SIZE = 256 };
union Scratch { long double alignment; unsigned char bytes[SCRATCH_SIZE]; };
struct Session {
    union Scratch scratch[SCRATCH_COUNT];
    unsigned char occupied[SCRATCH_COUNT];
    int retiring;
    meo_tree_registry registry;
    meo_tree_key keys[4];
    lv_display_t *display;
    lv_indev_t *input;
    lv_obj_t *original, *screen;
    lv_event_dsc_t *click;
    uint16_t *draw;
    unsigned char rgb[W * H * 3];
    int x, y, pressed, frames, pumping, flushing, stopping;
    Notify notify;
    void *context;
    void (*done)(void *);
    void *completion;
};

static struct Session *owner;
static struct {
    int sessions, displays, devices, buffers, objects, registrations, flushes, vendor, scratch;
} live;

#ifndef TREE_PROBE
#define STAGE(id) 1
#define SCRATCH_USED(n) ((void)0)
#define DURING_FLUSH(s) ((void)0)
#define BEFORE_READY(s) ((void)0)
#define ALLOC(bytes) calloc(1, bytes)
#endif

/* Monitor the built-in fixed LVGL pool, including its own bookkeeping block. */
void *tree_malloc(size_t);
void *tree_realloc(void *, size_t);
void tree_free(void *);
size_t lv_tlsf_block_size(void *);
static int reserved(void *ptr) {
    if (!ptr || !live.scratch) return -1;
    for (int i = 0; i < SCRATCH_COUNT; ++i)
        if (ptr == owner->scratch[i].bytes) return i;
    return -1;
}
void *lv_malloc_core(size_t n) {
    if (owner->retiring || owner->stopping) {
        for (int i = 0; i < SCRATCH_COUNT && n <= SCRATCH_SIZE; ++i) {
            if (owner->occupied[i]) continue;
            owner->occupied[i] = 1;
            ++live.scratch;
            SCRATCH_USED(live.scratch);
            return owner->scratch[i].bytes;
        }
        abort(); /* A changed vendor cleanup contract must fail verification. */
    }
    void *block = tree_malloc(n);
    if (block) ++live.vendor;
    return block;
}
void lv_free_core(void *ptr) {
    if (!ptr) return;
    int i = reserved(ptr);
    if (i >= 0) {
        if (!owner->occupied[i]) abort();
        owner->occupied[i] = 0;
        --live.scratch;
    } else {
        --live.vendor;
        tree_free(ptr);
    }
}
void *lv_realloc_core(void *ptr, size_t n) {
    if (!ptr) return lv_malloc_core(n);
    if (reserved(ptr) >= 0) {
        if (n > SCRATCH_SIZE) abort();
        return ptr;
    }
    if (owner->retiring || owner->stopping) {
        size_t old = lv_tlsf_block_size(ptr);
        if (n <= old) return ptr;
        void *next = lv_malloc_core(n);
        memcpy(next, ptr, old);
        lv_free_core(ptr);
        return next;
    }
    return tree_realloc(ptr, n);
}

int treeBalanced(void) {
    return !owner && !live.sessions && !live.displays && !live.devices && !live.buffers &&
           !live.objects && !live.registrations && !live.flushes && !live.vendor && !live.scratch;
}

static lv_obj_t *object(int kind) {
    return meo_tree_lookup(&owner->registry, kind, owner->keys[kind]);
}

static void deleted(lv_event_t *event) {
    meo_tree_key *key = ui_data(event);
    if (ui_code(event) != LV_EVENT_DELETE ||
        !meo_tree_deleted(&owner->registry, key->type, *key)) abort();
    --live.objects;
    --live.registrations;
}

static int watch(int kind, lv_obj_t *obj) {
    meo_tree_key *key = &owner->keys[kind];
    if (!meo_tree_track(&owner->registry, kind, obj, key)) return 0;
    if (!lv_obj_add_event_cb(obj, deleted, LV_EVENT_DELETE, key)) {
        meo_tree_deleted(&owner->registry, kind, *key);
        return 0;
    }
    ++live.objects;
    ++live.registrations;
    return 1;
}

int treeCurrent(struct Session *s, int slot, int generation) {
    if (!s || s != owner || s->stopping || !s->click || generation <= 0) return 0;
    meo_tree_key button = s->keys[BUTTON];
    return slot == (int)button.slot && generation == (int)button.generation && object(BUTTON) != NULL;
}

int treeClickCode(void) { return LV_EVENT_CLICKED; }

static void clicked(lv_event_t *event) {
    struct Session *s = ui_data(event);
    meo_tree_key key = s->keys[BUTTON];
    struct Click click = {(int)key.slot, (int)key.generation, (int)ui_code(event)};
    if (click.code == LV_EVENT_CLICKED && treeCurrent(s, click.slot, click.generation))
        s->notify(s->context, &click);
}

static void remove_tree(struct Session *s) {
    if (!s->screen) return;
    s->retiring = 1;
    if (s->click) {
        if (!ui_remove(object(BUTTON), s->click)) abort();
        s->click = NULL;
        --live.registrations;
    }
    if (ui_original(s->display) == s->screen) ui_load(s->original);
    ui_destroy(s->screen);
    s->screen = NULL;
    s->retiring = 0;
    if (live.objects || live.registrations || live.scratch) abort();
}

int treeBuild(void) {
    struct Session *s = owner;
    if (!s || s->screen || s->stopping || s->pumping) return 0;
    s->screen = ui_screen();
    if (!s->screen || !watch(SCREEN, s->screen) || !STAGE(6)) goto fail;
    lv_obj_t *button = make_button(s->screen);
    if (!button || !watch(BUTTON, button) || !STAGE(7)) goto fail;
    lv_obj_t *label = make_label(button);
    if (!label || !watch(LABEL, label)) goto fail;
    if (!STAGE(8)) goto fail;
    if (s->keys[BUTTON].generation > INT_MAX) goto fail;
    s->click = lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, s);
    if (!s->click) goto fail;
    ++live.registrations;
    if (!STAGE(9)) goto fail;
    ui_load(s->screen);
    if (ui_original(s->display) != s->screen || !STAGE(10)) goto fail;
    return (int)s->keys[BUTTON].generation;
fail:
    remove_tree(s);
    return 0;
}

static int active(int generation) {
    return owner && !owner->pumping && treeCurrent(owner, (int)owner->keys[BUTTON].slot, generation);
}

int treeLabel(int generation, const char *text) {
    if (!active(generation) || !object(LABEL) || !text || strlen(text) > 16) return 0;
    ui_copy(object(LABEL), text);
    const char *copy = lv_label_get_text(object(LABEL));
    return copy && !strcmp(copy, text);
}

int treeDelete(int generation) {
    if (!active(generation)) return 0;
    remove_tree(owner);
    return !object(SCREEN) && !object(BUTTON) && !object(LABEL);
}

static void snapshot(lv_indev_t *device, lv_indev_data_t *data) {
    struct Session *s = lv_indev_get_user_data(device);
    data->point.x = s->x;
    data->point.y = s->y;
    data->state = s->pressed && !s->stopping ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = false;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
    struct Session *s = lv_display_get_user_data(display);
    if (!s->pumping || s->flushing || pixels != (uint8_t *)s->draw ||
        area->x1 || area->y1 || area->x2 != W - 1 || area->y2 != H - 1) abort();
    ++live.flushes;
    s->flushing = 1;
    DURING_FLUSH(s);
    for (int i = 0; i < W * H; ++i) {
        unsigned v = s->draw[i];
        s->rgb[i*3] = (unsigned char)(((v >> 11) * 255) / 31);
        s->rgb[i*3+1] = (unsigned char)((((v >> 5) & 63) * 255) / 63);
        s->rgb[i*3+2] = (unsigned char)(((v & 31) * 255) / 31);
    }
    ++s->frames;
    BEFORE_READY(s);
    lv_display_flush_ready(display);
    s->flushing = 0;
    --live.flushes;
}

static void shutdown_session(struct Session *s) {
    if (s->pumping || s->flushing) abort();
    void (*done)(void *) = s->done;
    void *context = s->completion;
    s->stopping = 1;
    if (s->input) lv_indev_enable(s->input, false);
    remove_tree(s);
    meo_tree_stop(&s->registry);
    if (s->input) {
        lv_indev_delete(s->input);
        --live.devices;
    }
    if (s->display) {
        lv_display_delete(s->display);
        --live.displays;
    }
    if (s->draw) {
        free(s->draw);
        --live.buffers;
    }
    if (live.sessions) {
        ui_finish();
        --live.sessions;
    }
    owner = NULL;
    free(s);
    if (!treeBalanced()) abort();
    if (done) done(context);
}

struct Session *treeStart(Notify notify, void *context) {
    if (!notify || !treeBalanced() || lv_is_initialized()) return NULL;
    struct Session *s = ALLOC(sizeof *s);
    if (!s) return NULL;
    owner = s;
    s->notify = notify;
    s->context = context;
    if (!meo_tree_start(&s->registry) || !STAGE(1)) goto fail;
    ui_initialize();
    ++live.sessions;
    if (!STAGE(2)) goto fail;
    s->draw = ALLOC(W * H * sizeof *s->draw);
    if (!s->draw) goto fail;
    ++live.buffers;
    if (!STAGE(3)) goto fail;
    s->display = lv_display_create(W, H);
    if (!s->display) goto fail;
    ++live.displays;
    s->original = ui_original(s->display);
    if (!s->original || !STAGE(4)) goto fail;
    lv_display_set_user_data(s->display, s);
    lv_display_set_buffers(s->display, s->draw, NULL, W * H * sizeof *s->draw, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(s->display, flush);
    s->input = lv_indev_create();
    if (!s->input) goto fail;
    ++live.devices;
    lv_indev_set_type(s->input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_user_data(s->input, s);
    lv_indev_set_read_cb(s->input, snapshot);
    if (!STAGE(5)) goto fail;
    return s;
fail:
    shutdown_session(s);
    return NULL;
}

void treeStop(struct Session *s, void (*done)(void *), void *context) {
    if (!s || s != owner || s->stopping) abort();
    s->stopping = 1;
    s->done = done;
    s->completion = context;
    if (!s->pumping) shutdown_session(s);
}

int treeTick(int x, int y, int pressed) {
    struct Session *s = owner;
    if (!s || !s->screen || s->pumping || s->stopping ||
        x < 0 || x >= W || y < 0 || y >= H || (pressed != 0 && pressed != 1)) return -1;
    s->x = x;
    s->y = y;
    s->pressed = pressed;
    s->pumping = 1;
    lv_tick_inc(40);
    lv_timer_handler();
    s->pumping = 0;
    if (s->stopping) {
        shutdown_session(s);
        return -1;
    }
    return s->frames;
}

int treeWrite(void) {
    struct Session *s = owner;
    if (!s || !s->frames || s->stopping || s->pumping) return 0;
    if (printf("P3\n%d %d\n255\n", W, H) < 0) return 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const unsigned char *rgb = s->rgb + 3 * (y * W + x);
            if (printf("%d %d %d ", rgb[0], rgb[1], rgb[2]) < 0) return 0;
        }
        if (putchar('\n') == EOF) return 0;
    }
    return fflush(stdout) == 0;
}
