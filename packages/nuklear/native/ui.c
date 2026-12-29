/* Sole Nuklear implementation. All calls, including release, are serialized
   on the creating thread. The backend receives copies, never nk pointers. */
#include "storage.h"
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#if NK_INCLUDE_FIXED_TYPES != 1 || NK_INCLUDE_VERTEX_BUFFER_OUTPUT != 1 || NK_UINT_DRAW_INDEX != 1
#error Inconsistent Nuklear features
#endif
#if defined(NK_IMPLEMENTATION) || defined(NK_INCLUDE_DEFAULT_ALLOCATOR) || \
    defined(NK_INCLUDE_FONT_BAKING) || defined(NK_INCLUDE_DEFAULT_FONT) || \
    defined(NK_INCLUDE_COMMAND_USERDATA) || defined(NK_INCLUDE_STANDARD_BOOL) || \
    defined(NK_INCLUDE_STANDARD_IO) || defined(NK_INCLUDE_STANDARD_VARARGS) || \
    defined(NK_BUTTON_TRIGGER_ON_RELEASE) || defined(NK_KEYSTATE_BASED_INPUT) || \
    defined(NK_ZERO_COMMAND_MEMORY)
#error Unexpected Nuklear configuration
#endif
#define NK_IMPLEMENTATION
#include "nuklear.h"

#ifndef MN_ALLOC
#define MN_ALLOC(n) calloc(1, (n))
#define MN_FREE(p) free(p)
#endif

enum { STATE = -1, RANGE = -2, SPACE = -3, STALE = -4, INVALID = -5 };
enum { IDLE, INPUT, LAYOUT, DRAW };
enum { WINDOW = 1, GROUP, TREE, COMBO, MENU, DIALOG, STYLE, LIST_VIEW,
       MENU_BAR, CONTEXT_MENU, FREE_LAYOUT, BUTTON_STYLE, CANVAS, DISABLED,
       TIP, CHART, BUTTON_SKIN, BUTTON_LAYOUT };
enum { ENTER_KEY=5, NEXT_FIELD=11, PREVIOUS_FIELD, ESCAPE_FIELD, COMMIT_FIELD, SPACE_KEY, KEY_COUNT=46 };
enum { ARENA = 256*1024, COMMANDS = 128*1024, VERTICES = 1024*1024,
       INDICES = 512*1024, OUTPUT = COMMANDS + VERTICES + INDICES };
typedef struct { float x, y, u, v; unsigned char rgba[4]; } Vertex;
_Static_assert(sizeof(nk_draw_index) == 4 && sizeof(nk_rune) == 4 &&
               sizeof(nk_size) == 8 && sizeof(nk_handle) == 8, "Nuklear desktop ABI");
_Static_assert(sizeof(Vertex) == 20 && offsetof(Vertex, u) == 8 &&
               offsetof(Vertex, rgba) == 16 && sizeof(struct nk_rect) == 16, "vertex ABI");
_Static_assert(sizeof(struct nk_page_element) < 4096, "recheck arena reserve");
_Static_assert(sizeof(struct nk_context) == 18744 && sizeof(struct nk_draw_command) == 32 &&
               NK_INPUT_MAX == 16 && NK_UTF_SIZE == 4, "unreviewed Nuklear layout");

static atomic_uint last_id;
static int identity(void) {
    unsigned n = atomic_load(&last_id);
    while (n < INT_MAX) {
        if (atomic_compare_exchange_weak(&last_id, &n, n+1)) return (int)n+1;
    }
    return 0;
}

#include "atlas.h"

typedef struct {
    int dynamic, used;
    struct nk_allocator allocator;
    unsigned char *fixed;
} Storage;

typedef struct {
    int length, cursor;
    char bytes[1024];
} EditVersion;

typedef struct {
    struct nk_context nk;
    Storage *storage;
    unsigned char *arena, *output;
    struct nk_buffer commands, vertices, indices;
    Atlas fonts[2];
    struct nk_user_font overrides[32];
    int styles, font, pending, images[32];
    /* View handles are renderer IDs. The public ID always names a local slot.
       Nuklear keeps cursor addresses, so these records must never move. */
    struct nk_image views[32];
    struct nk_cursor cursors[NK_CURSOR_COUNT];
    int cursor_ids[NK_CURSOR_COUNT];
    int phase, stack[8], rows[9], depth, window, visible, popup, widgets, text_bytes;
    int frame, batches, row_count;
    float ratios[9][16]; /* nk_layout_row borrows until the next row. */
    int free_left, menu_used, canvas_ops;
    int disabled, cancelled, offset_calls, stop_focus;
    struct MnKeys keys[KEY_COUNT];
    struct MnPointer buttons[NK_BUTTON_MAX];
    struct nk_input saved_input;
    struct nk_mouse pointer;
    struct nk_rect canvas, old_clip;
    /* Field buffers are borrowed only during a call. Keep just the focused
       editor's cursor, rollback snapshot and copied selection across frames. */
    struct nk_edit_state cursor;
    EditVersion history[9];
    int current_version, last_version;
    int64_t focus, active, fields[96];
    int field_count, action, original_bytes, selection_bytes;
    char edit[1025], insertion[1025], original[1024], selection[1024];
    struct nk_list_view list;
    int list_height;
} Ui;

static void *allocate(nk_handle unused, void *old, nk_size size) {
    (void)unused;
    if (old) return NULL;
    return MN_ALLOC(size);
}
static void release(nk_handle unused, void *ptr) {
    (void)unused;
    MN_FREE(ptr);
}

/* Native callers may supply an aligned span and keep it alive through
   mn_drop. The Meo owner reserves the same span in its storage field. */
static int init_fixed(Storage *s, void *span, size_t size) {
    if (!s || !span || (uintptr_t)span % 16 || size < ARENA + OUTPUT) return 0;
    memset(s, 0, sizeof *s);
    s->fixed = span;
    return 1;
}

size_t mn_fixed_size(void) { return ARENA + OUTPUT; }

uint8_t *mn_fixed(void *span, size_t size) {
    Storage *s = MN_ALLOC(sizeof *s);
    if (!s) return NULL;
    if (!init_fixed(s, span, size)) { MN_FREE(s); return NULL; }
    return (uint8_t *)s;
}

uint8_t *mn_storage(int64_t mode) {
    if (mode != 0 && mode != 1) return NULL;
    Storage *s = MN_ALLOC(sizeof *s + (mode ? 0 : 15 + ARENA + OUTPUT));
    if (!s) return NULL;
    if (!mode) {
        uintptr_t base = ((uintptr_t)(s+1) + 15) & ~(uintptr_t)15;
        if (!init_fixed(s, (void *)base, ARENA + OUTPUT)) { MN_FREE(s); return NULL; }
    } else {
        s->dynamic = 1;
        s->allocator.alloc = allocate;
        s->allocator.free = release;
    }
    return (uint8_t *)s;
}

void mn_release(uint8_t *owner) {
    if (!owner) return;
    if (((Storage *)owner)->used) abort();
    MN_FREE(owner);
}

static void *acquire(Storage *s, size_t offset, size_t size) {
    return s->dynamic ? s->allocator.alloc(s->allocator.userdata, NULL, size) : s->fixed + offset;
}
static void relinquish(Storage *s, void *p) {
    if (p && s->dynamic) s->allocator.free(s->allocator.userdata, p);
}

uint8_t *mn_open(void *storage) {
    Storage *s = storage;
    if (!s || s->used) return NULL;
    Ui *u = MN_ALLOC(sizeof *u);
    if (!u) return NULL;
    u->storage = s;
    u->arena = acquire(s, 0, ARENA);
    if (!u->arena || !bake(&u->fonts[0], NULL, 16) ||
        !nk_init_fixed(&u->nk, u->arena, ARENA, &u->fonts[0].font)) {
        relinquish(s, u->arena);
        MN_FREE(u);
        return NULL;
    }
    s->used = 1;
    return (uint8_t *)u;
}

/* The pin has one disabled bit per window, including individual controls. */
static void disable(Ui *u) {
    if (!u->disabled++) {
        u->saved_input = u->nk.input;
        u->nk.input = (struct nk_input){0};
        u->nk.input.mouse.pos = u->nk.input.mouse.prev = nk_vec2(-32768,-32768);
        nk_widget_disable_begin(&u->nk);
    }
}
static void enable(Ui *u) {
    if (!--u->disabled) {
        nk_widget_disable_end(&u->nk);
        u->nk.input = u->saved_input;
    }
}
static void pop(Ui *u) {
    struct nk_context *n = &u->nk;
    switch (u->stack[--u->depth]) {
    case WINDOW: nk_end(n); u->visible = 0; break;
    case GROUP: nk_group_end(n); break;
    case DISABLED:
        enable(u);
        u->rows[u->depth] = u->rows[u->depth+1];
        break;
    case LIST_VIEW:
        nk_list_view_end(&u->list);
        u->list = (struct nk_list_view){0};
        u->list_height = 0;
        break;
    case TREE: nk_tree_pop(n); break;
    case COMBO: nk_combo_end(n); u->popup = 0; break;
    case MENU: nk_menu_end(n); u->popup = 0; break;
    case DIALOG: nk_popup_end(n); u->popup = 0; break;
    case TIP: nk_tooltip_end(n); u->popup = 0; break;
    case CHART: nk_chart_end(n); break;
    case BUTTON_SKIN:
        for (int i=0; i<3; ++i) nk_style_pop_style_item(n);
        break;
    case BUTTON_LAYOUT: nk_style_pop_flags(n); nk_style_pop_vec2(n); break;
    case CONTEXT_MENU: nk_contextual_end(n); u->popup = 0; break;
    case MENU_BAR: nk_menubar_end(n); break;
    case FREE_LAYOUT: nk_layout_space_end(n); u->free_left = 0; break;
    case BUTTON_STYLE:
        nk_style_pop_float(n);
        nk_style_pop_color(n);
        nk_style_pop_style_item(n);
        break;
    case CANVAS: nk_push_scissor(nk_window_get_canvas(n),u->old_clip); break;
    case STYLE: nk_style_pop_font(n); nk_style_pop_color(n); break;
    }
}

/* The pinned clear truncates the list if its active window is hidden.
   Keep every submitted hidden window linked until it is shown or closed. */
static void restore_visible_focus(struct nk_context *n) {
    if (n->active && !(n->active->flags & NK_WINDOW_HIDDEN)) return;
    struct nk_window *next = n->end;
    while (next && (next->flags & NK_WINDOW_HIDDEN)) next = next->prev;
    if (next) nk_window_set_focus(n,next->name_string);
    else n->active = NULL;
}

int64_t mn_clear(void *ctx) {
    Ui *u = ctx;
    if (u->pending) mn_commit(u, u->pending, 0);
    if (u->phase == IDLE) return 0;
    if (u->phase == INPUT) nk_input_end(&u->nk);
    while (u->depth) pop(u);
    if (u->output) {
        nk_buffer_free(&u->indices);
        nk_buffer_free(&u->vertices);
        nk_buffer_free(&u->commands);
        /* Also restore the lookup table used to tessellate round corners. */
        nk_draw_list_init(&u->nk.draw_list);
        memset(&u->commands, 0, sizeof u->commands);
        memset(&u->vertices, 0, sizeof u->vertices);
        memset(&u->indices, 0, sizeof u->indices);
        relinquish(u->storage, u->output);
        u->output = NULL;
    }
    restore_visible_focus(&u->nk);
    nk_clear(&u->nk);
    if (u->phase != DRAW) u->field_count = 0;
    int found = 0;
    for (int i=0; i<u->field_count; ++i)
        if (u->fields[i] == u->active) found = 1;
    if (!found || u->active != u->focus) {
        u->active = 0;
        u->stop_focus = 0;
        u->selection_bytes = u->original_bytes = 0;
    }
    u->focus = u->active;
    u->action = 0;
    u->insertion[0] = 0;
    u->phase = IDLE;
    u->row_count = u->canvas_ops = u->offset_calls = 0;
    u->styles = u->frame = u->window = u->widgets = u->text_bytes = u->batches = 0;
    return 0;
}

void mn_drop(uint8_t *owner) {
    Ui *u = (Ui *)owner;
    if (!u) return;
    mn_clear(u);
    nk_free(&u->nk);
    reset_atlas(&u->fonts[u->font]);
    relinquish(u->storage, u->arena);
    u->storage->used = 0;
    MN_FREE(u);
}

int64_t mn_input(void *ctx) {
    Ui *u = ctx;
    if (u->phase == DRAW) mn_clear(u);
    if (u->phase != IDLE || u->pending) return STATE;
    nk_input_begin(&u->nk);
    u->cancelled = 0;
    for (int i=0; i<KEY_COUNT; ++i) u->keys[i].pressed = u->keys[i].released = 0;
    for (int i=0; i<NK_BUTTON_MAX; ++i) u->buttons[i].pressed = u->buttons[i].released = 0;
    u->phase = INPUT;
    return 0;
}
int64_t mn_pointer(void *ctx, int64_t x, int64_t y, int64_t down) {
    return mn_mouse(ctx,(double)x,(double)y,1,down);
}
int64_t mn_mouse(void *ctx, double x, double y, int64_t button, int64_t down) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (!(x >= -16384 && x <= 16384 && y >= -16384 && y <= 16384) ||
        button < 0 || button > NK_BUTTON_MAX) return RANGE;
    nk_input_motion(&u->nk, (int)x, (int)y);
    if (button) {
        enum nk_buttons b = (enum nk_buttons)(button-1);
        struct MnPointer *p = &u->buttons[b];
        if (!!down != p->down) {
            p->down = !!down;
            if (down) {
                p->pressed = 1;
                p->press_x = (int)x;
                p->press_y = (int)y;
            } else {
                p->released = 1;
                p->release_x = (int)x;
                p->release_y = (int)y;
            }
        }
        nk_input_button(&u->nk, b, (int)x, (int)y, !!down);
    }
    return 0;
}
int64_t mn_cancel(void *ctx) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    memset(&u->nk.input, 0, sizeof u->nk.input);
    u->nk.input.mouse.pos = u->nk.input.mouse.prev = nk_vec2(-1,-1);
    memset(u->keys,0,sizeof u->keys);
    memset(u->buttons,0,sizeof u->buttons);
    u->cancelled = 1;
    u->stop_focus = 0;
    for (struct nk_window *win=u->nk.begin; win; win=win->next) {
        win->property = (struct nk_property_state){0};
        win->edit = (struct nk_edit_state){0};
    }
    u->active = 0;
    u->original_bytes = 0;
    u->insertion[0] = 0;
    u->selection_bytes = 0;
    u->action = 0;
    u->focus = u->active;
    return 0;
}
int64_t mn_scroll(void *ctx, int64_t delta) {
    return mn_wheel(ctx,0,(double)delta);
}
int64_t mn_wheel(void *ctx, double dx, double dy) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (!(dx >= -100 && dx <= 100 && dy >= -100 && dy <= 100)) return RANGE;
    nk_input_scroll(&u->nk, nk_vec2((float)dx, (float)dy));
    return 0;
}
int64_t mn_focus(void *ctx, int64_t id) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (id < 0 || id > INT_MAX) return RANGE;
    u->focus = id;
    return 0;
}
int64_t mn_key(void *ctx, int64_t key, int64_t down) {
    static const enum nk_keys keys[] = {
        NK_KEY_TEXT_SELECT_ALL, NK_KEY_DEL, NK_KEY_BACKSPACE, NK_KEY_LEFT, NK_KEY_RIGHT,
        NK_KEY_ENTER, NK_KEY_SHIFT, NK_KEY_TEXT_START, NK_KEY_TEXT_END, NK_KEY_UP, NK_KEY_DOWN,
        NK_KEY_NONE, NK_KEY_NONE, NK_KEY_NONE, NK_KEY_NONE, NK_KEY_NONE,
        NK_KEY_CTRL, NK_KEY_ALT, NK_KEY_COPY, NK_KEY_CUT, NK_KEY_PASTE,
        NK_KEY_TEXT_INSERT_MODE, NK_KEY_TEXT_REPLACE_MODE, NK_KEY_TEXT_RESET_MODE,
        NK_KEY_TEXT_LINE_START, NK_KEY_TEXT_LINE_END, NK_KEY_TEXT_UNDO, NK_KEY_TEXT_REDO,
        NK_KEY_TEXT_WORD_LEFT, NK_KEY_TEXT_WORD_RIGHT, NK_KEY_SCROLL_START, NK_KEY_SCROLL_END,
        NK_KEY_SCROLL_DOWN, NK_KEY_SCROLL_UP, NK_KEY_F1, NK_KEY_F2, NK_KEY_F3, NK_KEY_F4,
        NK_KEY_F5, NK_KEY_F6, NK_KEY_F7, NK_KEY_F8, NK_KEY_F9, NK_KEY_F10, NK_KEY_F11, NK_KEY_F12
    };
    _Static_assert(sizeof keys / sizeof *keys == KEY_COUNT, "key map");
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (key < 0 || key >= KEY_COUNT) return RANGE;
    struct MnKeys *state = &u->keys[key];
    if (!!down != state->down) {
        state->down = !!down;
        if (down) state->pressed = 1;
        else state->released = 1;
    }
    if (key == NEXT_FIELD || key == PREVIOUS_FIELD) {
        if (!down) return 0;
        int delta = key == NEXT_FIELD ? 1 : -1;
        int at = delta == 1 ? -1 : 0;
        for (int i=0; i<u->field_count; ++i)
            if (u->fields[i] == u->focus) at = i;
        for (int i=0; i<u->field_count; ++i) {
            at = (at + delta + u->field_count) % u->field_count;
            if (u->fields[at] > 0) { u->focus = u->fields[at]; break; }
        }
        return 0;
    }
    if (key == ESCAPE_FIELD || key == COMMIT_FIELD) {
        if (down) u->action = (int)key;
        return 0;
    }
    /* Clipboard text is staged by the host. Never let a second native cut,
       paste or history mutation bypass the editor's capacity checks. */
    enum nk_keys code = keys[key];
    if (code != NK_KEY_NONE && code != NK_KEY_COPY && code != NK_KEY_CUT &&
        code != NK_KEY_PASTE && code != NK_KEY_TEXT_UNDO && code != NK_KEY_TEXT_REDO)
        nk_input_key(&u->nk,code,!!down);
    return 0;
}
int64_t mn_unicode(void *ctx, int64_t rune) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (rune < 32 || rune > 0x10ffff || (rune >= 0xd800 && rune <= 0xdfff)) return RANGE;
    int length = rune < 128 ? 1 : rune < 2048 ? 2 : rune < 65536 ? 3 : 4;
    if (u->nk.input.keyboard.text_len + length >= NK_INPUT_MAX) return SPACE;
    nk_input_unicode(&u->nk, (nk_rune)rune);
    return 0;
}
int64_t mn_layout(void *ctx) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    nk_input_end(&u->nk);
    u->pointer = u->nk.input.mouse;
    if (u->stop_focus && u->buttons[NK_BUTTON_LEFT].pressed) u->focus = 0;
    u->field_count = 0;
    u->selection_bytes = 0;
    u->phase = LAYOUT;
    return 0;
}

static int interactive(Ui *u) {
    struct nk_context *n = &u->nk;
    return !u->disabled && !(n->current->layout->flags & NK_WINDOW_ROM) &&
           (n->active == n->current || (n->current->layout->type & NK_PANEL_SET_POPUP));
}

static int style_scope(Ui *u) {
    if (!u->visible || u->depth>=8) return 0;
    int top = u->stack[u->depth-1];
    return top != FREE_LAYOUT && top != CANVAS && top != CHART;
}
#include "widgets.h"
#include "interaction.h"
#include "appearance.h"
#include "components.h"
#undef WIDGET
#include "primitives.h"
#include "output.h"
