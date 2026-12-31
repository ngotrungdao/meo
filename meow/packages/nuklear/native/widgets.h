/* Limit work before calling Nuklear: some upstream panel paths assume
   allocation succeeds. Keep space for all eight matching end calls. */
static int valid_utf8(const char *s, int len) {
    for (int i = 0; i < len;) {
        nk_rune rune;
        char enc[NK_UTF_SIZE];
        int n = nk_utf_decode(s+i, &rune, len-i);
        if (!rune || n <= 0 || n > len-i || nk_utf_encode(rune, enc, sizeof enc) != n ||
            memcmp(enc, s+i, n)) return 0;
        i += n;
    }
    return 1;
}
static int text_ok(const char *s, size_t max) {
    return s && strlen(s) <= max && valid_utf8(s, (int)strlen(s));
}
static int reserve(Ui *u, int bytes) {
    if (!u->visible || !u->rows[u->depth]) return STATE;
    struct nk_buffer *m = &u->nk.memory;
    if (u->widgets >= 96 || u->text_bytes + bytes > 4096 || m->allocated + 65536 > m->size) {
        mn_clear(u);
        return SPACE;
    }
    if (u->stack[u->depth-1] == FREE_LAYOUT) u->rows[u->depth] = 0;
    ++u->widgets;
    u->text_bytes += bytes;
    return 0;
}
#define WIDGET(u, bytes) do { int status_ = reserve(u, bytes); if (status_) return status_; } while (0)

static int box(double x, double y, double w, double h) {
    return x >= 0 && x <= 8192 && y >= 0 && y <= 8192 &&
           w >= 1 && w <= 8192 && h >= 1 && h <= 8192;
}
static int open_window(Ui *u, const char *title, double x, double y, double width,
                       double height, nk_flags flags) {
    if (u->phase != LAYOUT || u->depth) return STATE;
    if (!text_ok(title,NK_WINDOW_MAX_NAME-1) || !*title ||
        !box(x,y,width,height) || width < 96 || height < 64) return RANGE;
    struct nk_window *win = nk_window_find(&u->nk,title);
    if (win && win->seq == u->nk.seq) return STATE;
    if (u->window >= 8 || u->nk.memory.allocated + 65536 > u->nk.memory.size) {
        mn_clear(u);
        return SPACE;
    }
    ++u->window;
    u->menu_used = 0;
    if (!nk_begin(&u->nk,title,nk_rect((float)x,(float)y,(float)width,(float)height),
                  NK_WINDOW_TITLE | NK_WINDOW_BORDER | NK_WINDOW_MINIMIZABLE | flags)) {
        nk_end(&u->nk);
        return 0;
    }
    u->visible = 1;
    u->stack[u->depth++] = WINDOW;
    u->rows[u->depth] = 0;
    return 1;
}
int64_t mn_window(void *ctx, const char *title, int64_t width, int64_t height) {
    Ui *u = ctx;
    return open_window(u,title,0,0,(double)width,(double)height,0);
}
int64_t mn_collapse(void *ctx, const char *title, int64_t collapsed) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    if (!text_ok(title, NK_WINDOW_MAX_NAME-1) || !nk_window_find(&u->nk, title)) return RANGE;
    nk_window_collapse(&u->nk, title, collapsed ? NK_MINIMIZED : NK_MAXIMIZED);
    return 0;
}
static int reserve_row(Ui *u, int64_t height) {
    if (!u->visible) return STATE;
    if (u->stack[u->depth-1] == CANVAS || u->stack[u->depth-1] == FREE_LAYOUT ||
        u->stack[u->depth-1] == CHART) return STATE;
    if (height < 1 || height > 1024 || (u->list_height && height != u->list_height)) return RANGE;
    if (++u->row_count > 96) { mn_clear(u); return SPACE; }
    return 0;
}
int64_t mn_row(void *ctx, int64_t height, int64_t width, int64_t columns) {
    Ui *u = ctx;
    if (!u->visible) return STATE;
    if (columns < 1 || columns > 32 || width < 0 || width > 8192 || width * columns > 16384)
        return RANGE;
    int status = reserve_row(u,height);
    if (status) return status;
    if (width) nk_layout_row_static(&u->nk, (float)height, (int)width, (int)columns);
    else nk_layout_row_dynamic(&u->nk, (float)height, (int)columns);
    u->rows[u->depth] = (int)columns;
    return 0;
}
int64_t mn_min_row(void *ctx, int64_t height, int64_t columns) {
    Ui *u = ctx;
    if (columns < 1 || columns > 32) return RANGE;
    int status = reserve_row(u,height);
    if (status) return status;
    nk_layout_set_min_row_height(&u->nk,(float)height);
    nk_layout_row_dynamic(&u->nk,0,(int)columns);
    nk_layout_reset_min_row_height(&u->nk);
    u->rows[u->depth] = (int)columns;
    return 0;
}
int64_t mn_widths(void *ctx, int64_t height, void *bytes, int64_t capacity, int64_t mode) {
    Ui *u = ctx;
    if (!u->visible) return STATE;
    if (mode < 0 || mode > 2 || !bytes || capacity < 2 || capacity > 32 || capacity % 2 ||
        capacity / 2 > NK_MAX_LAYOUT_ROW_TEMPLATE_COLUMNS) return RANGE;
    /* Validate the entire template before mutating the current layout.
       Nuklear copies the widths into its panel. No caller buffer survives. */
    const uint8_t *data = bytes;
    int widths[16], total = 0, columns = (int)capacity / 2;
    for (int i = 0; i < columns; ++i) {
        widths[i] = data[2*i] + 256 * data[2*i+1];
        total += widths[i];
        if (widths[i] > 8192 || total > 16384 || (mode && !widths[i])) return RANGE;
    }
    int status = reserve_row(u,height);
    if (status) return status;
    if (mode == 1) {
        float *ratios = u->ratios[u->depth];
        for (int i=0;i<columns;++i) ratios[i] = (float)widths[i] / total;
        nk_layout_row(&u->nk,NK_DYNAMIC,(float)height,columns,ratios);
        u->rows[u->depth] = columns;
        return 0;
    }
    /* The pin divides by the number of unbounded columns on overflow.
       All of our minima are bounded. Distribute only positive surplus. */
    struct nk_panel *panel = u->nk.current->layout;
    float available = nk_layout_row_calculate_usable_space(&u->nk.style,panel->type,panel->bounds.w,columns);
    float surplus = NK_MAX(0.0f,available-total) / columns;
    nk_layout_row_template_begin(&u->nk, (float)height);
    for (int i = 0; i < columns; ++i) {
        if (mode == 2) nk_layout_row_template_push_static(&u->nk,widths[i]+surplus);
        else if (widths[i]) nk_layout_row_template_push_static(&u->nk, (float)widths[i]);
        else nk_layout_row_template_push_dynamic(&u->nk);
    }
    nk_layout_row_template_end(&u->nk);
    u->rows[u->depth] = columns;
    return 0;
}
int64_t mn_columns(void *ctx, int64_t height, void *bytes, int64_t capacity) {
    return mn_widths(ctx,height,bytes,capacity,0);
}
struct MnRows mn_list(void *ctx, const char *title, int64_t height, int64_t count) {
    Ui *u = ctx;
    if (!u->visible || u->depth >= 8 || u->list_height || u->stack[u->depth-1] == FREE_LAYOUT)
        return (struct MnRows){STATE,0,0};
    if (!text_ok(title,48) || !*title || height < 1 || height > 1024 || count < 0 ||
        count > 1000000 || count * (height + (int)u->nk.style.window.spacing.y) > 16777216)
        return (struct MnRows){RANGE,0,0};
    int status = reserve(u,(int)strlen(title));
    if (status) return (struct MnRows){status,0,0};
    struct nk_list_view *view = &u->list;
    if (!nk_list_view_begin(&u->nk,view,title,NK_WINDOW_BORDER,(int)height,(int)count)) {
        /* The pinned implementation zeroes the offset before testing clipping. */
        if (view->scroll_pointer) *view->scroll_pointer = view->scroll_value;
        *view = (struct nk_list_view){0};
        return (struct MnRows){0,0,0};
    }
    /* Filtering can leave the previous scroll position beyond the new data. */
    if (view->begin >= count) {
        int stride = (int)height + (int)u->nk.style.window.spacing.y;
        int visible = nk_iceilf(u->nk.current->layout->clip.h / (float)stride);
        view->scroll_value = 0;
        view->begin = 0;
        view->end = NK_MIN((int)count, NK_MAX(visible,0));
    }
    u->list_height = (int)height;
    u->stack[u->depth++] = LIST_VIEW;
    u->rows[u->depth] = 0;
    return (struct MnRows){1,view->begin,view->end};
}
int64_t mn_space(void *ctx, int64_t count) {
    Ui *u = ctx;
    if (!u->visible || !u->rows[u->depth]) return STATE;
    if (u->stack[u->depth-1] == FREE_LAYOUT) return STATE;
    if (count < 1 || count > u->rows[u->depth]) return RANGE;
    WIDGET(u,0);
    nk_spacing(&u->nk, (int)count);
    return 0;
}
int64_t mn_offset(void *ctx) {
    Ui *u = ctx;
    nk_uint x, y;
    if (!u->visible) return STATE;
    nk_window_get_scroll(&u->nk, &x, &y);
    return y;
}
struct MnRect mn_bounds(void *ctx) {
    Ui *u = ctx;
    if (!u->visible || !u->rows[u->depth]) return (struct MnRect){0,0,-1,0};
    struct nk_rect r = nk_widget_bounds(&u->nk);
    return (struct MnRect){r.x,r.y,r.w,r.h};
}
int64_t mn_begin(void *ctx, int64_t kind, const char *title) {
    Ui *u = ctx;
    if (!u->visible || u->list_height || u->depth >= 8 || u->stack[u->depth-1] == FREE_LAYOUT ||
        kind < GROUP || kind > DIALOG ||
        (kind >= COMBO && (u->popup || (u->depth != 1 &&
          !(kind == MENU && u->stack[u->depth-1] == MENU_BAR))))) return STATE;
    if (!text_ok(title, 48) || !*title) return RANGE;
    WIDGET(u,(int)strlen(title));
    struct nk_context *n = &u->nk;
    int open = 0;
    switch (kind) {
    case GROUP: open = nk_group_begin(n, title, NK_WINDOW_BORDER); break;
    case TREE: open = nk_tree_push_hashed(n, NK_TREE_NODE, title, NK_MAXIMIZED,
                                          title, (int)strlen(title), 0); break;
    case COMBO: open = nk_combo_begin_label(n, title, nk_vec2(160,128)); break;
    case MENU: open = nk_menu_begin_label(n, title, NK_TEXT_LEFT, nk_vec2(160,128)); break;
    case DIALOG: open = nk_popup_begin(n, NK_POPUP_STATIC, title, NK_WINDOW_BORDER,
                                        nk_rect(8,8,180,112)); break;
    }
    if (!open) return 0;
    if (kind >= COMBO) u->popup = (int)kind;
    u->stack[u->depth++] = (int)kind;
    u->rows[u->depth] = 0;
    return 1;
}
int64_t mn_end(void *ctx, int64_t kind) {
    Ui *u = ctx;
    if (!u->depth || u->stack[u->depth-1] != kind) return STATE;
    pop(u);
    return 0;
}
int64_t mn_dismiss(void *ctx) {
    Ui *u = ctx;
    if (!u->popup || u->popup == TIP || u->stack[u->depth-1] != u->popup) return STATE;
    if (u->popup == COMBO) nk_combo_close(&u->nk);
    else if (u->popup == MENU) nk_menu_close(&u->nk);
    else if (u->popup == CONTEXT_MENU) nk_contextual_close(&u->nk);
    else nk_popup_close(&u->nk);
    return 0;
}

static const nk_flags text_align[] = {NK_TEXT_LEFT, NK_TEXT_CENTERED, NK_TEXT_RIGHT};
int64_t mn_aligned(void *ctx, const char *text, int64_t align) {
    Ui *u = ctx;
    if (!text_ok(text, 255) || align < 0 || align > 2) return RANGE;
    WIDGET(u,(int)strlen(text));
    nk_label(&u->nk, text, text_align[align]);
    return 0;
}
int64_t mn_label(void *ctx, const char *text) {
    return mn_aligned(ctx,text,0);
}
int64_t mn_selectable(void *ctx, const char *text, int64_t align, int64_t selected) {
    Ui *u = ctx;
    if (!text_ok(text, 255) || align < 0 || align > 2) return RANGE;
    WIDGET(u,(int)strlen(text));
    return nk_select_label(&u->nk,text,text_align[align],!!selected);
}
int64_t mn_button(void *ctx, const char *text, int64_t enabled) {
    Ui *u = ctx;
    if (!text_ok(text, 255)) return RANGE;
    WIDGET(u,(int)strlen(text));
    if (!enabled) disable(u);
    int clicked = nk_button_label(&u->nk, text);
    if (!enabled) enable(u);
    return enabled && clicked;
}
int64_t mn_check(void *ctx, const char *text, int64_t value) {
    Ui *u = ctx;
    if (!text_ok(text, 255)) return RANGE;
    WIDGET(u,(int)strlen(text));
    nk_bool on = !!value;
    nk_checkbox_label(&u->nk, text, &on);
    return on;
}
int64_t mn_radio(void *ctx, const char *text, int64_t selected) {
    Ui *u = ctx;
    if (!text_ok(text, 255)) return RANGE;
    WIDGET(u,(int)strlen(text));
    return nk_option_label(&u->nk, text, !!selected);
}
int64_t mn_slider(void *ctx, int64_t low, int64_t value, int64_t high, int64_t step) {
    Ui *u = ctx;
    if (low < 0 || low > value || value > high || high > 1000000 ||
        step < 1 || step > high-low || (high-low)%step || (value-low)%step) return RANGE;
    WIDGET(u,0);
    int current = (int)value;
    nk_slider_int(&u->nk, (int)low, &current, (int)high, (int)step);
    return current;
}
int64_t mn_progress(void *ctx, int64_t value, int64_t maximum) {
    Ui *u = ctx;
    if (value < 0 || maximum < 1 || maximum > 1000000 || value > maximum) return RANGE;
    WIDGET(u,0);
    nk_size current = (nk_size)value;
    nk_progress(&u->nk, &current, (nk_size)maximum, nk_true);
    return (int64_t)current;
}
#include "editing.h"
#include "controls.h"
int64_t mn_plot(void *ctx, void *bytes, int64_t capacity, int64_t count) {
    Ui *u = ctx;
    if (!bytes || count < 2 || count > 64 || count > capacity) return RANGE;
    WIDGET(u,0);
    if (nk_chart_begin(&u->nk, NK_CHART_LINES, (int)count, 0, 255)) {
        for (int i = 0; i < count; ++i) nk_chart_push(&u->nk, ((uint8_t *)bytes)[i]);
        nk_chart_end(&u->nk);
    }
    return 0;
}
static int image_slot(Ui *u, int64_t id) {
    for (int i = 0; i < 32; ++i) if (u->images[i] == id) return i;
    return -1;
}
static struct nk_image image_value(Ui *u, int64_t id) {
    return u->views[image_slot(u,id)];
}
static int64_t register_view(Ui *u, struct nk_image view) {
    int i = image_slot(u,0);
    if (i < 0 || !(u->images[i] = identity())) return SPACE;
    if (!view.handle.id) view.handle.id = u->images[i];
    u->views[i] = view;
    return u->images[i];
}
int64_t mn_register(void *ctx) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    return register_view(u,nk_image_id(0));
}
int64_t mn_texture(void *ctx, int64_t w, int64_t h) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    if (w<1 || h<1 || w>16384 || h>16384) return RANGE;
    return register_view(u,nk_subimage_id(0,(nk_ushort)w,(nk_ushort)h,nk_rect(0,0,(float)w,(float)h)));
}
int64_t mn_subimage(void *ctx, int64_t id, int64_t x, int64_t y, int64_t w, int64_t h) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    if (id <= 0 || image_slot(u,id)<0) return STALE;
    struct nk_image src = image_value(u,id);
    if (!src.w || src.handle.id != id || x<0 || y<0 || w<1 || h<1 ||
        w>src.w || h>src.h || x>src.w-w || y>src.h-h) return RANGE;
    return register_view(u,nk_subimage_id((int)id,src.w,src.h,nk_rect((float)x,(float)y,(float)w,(float)h)));
}
static void forget_view(Ui *u, int i) {
    for (int j=0;j<NK_CURSOR_COUNT;++j) {
        if (u->cursor_ids[j] != u->images[i]) continue;
        struct nk_style *s = &u->nk.style;
        if (s->cursor_active == &u->cursors[j]) s->cursor_active = NULL;
        if (s->cursor_last == &u->cursors[j]) s->cursor_last = NULL;
        s->cursors[j] = NULL;
        u->cursor_ids[j] = 0;
        u->cursors[j] = (struct nk_cursor){0};
    }
    u->images[i] = 0;
    u->views[i] = (struct nk_image){0};
}
int64_t mn_remove_view(void *ctx, int64_t id) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    int i = image_slot(u,id);
    if (id <= 0 || i < 0) return STALE;
    if (u->views[i].handle.id == id) return RANGE;
    forget_view(u,i);
    return 0;
}
int64_t mn_unregister(void *ctx, int64_t id) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    int i = image_slot(u,id);
    if (id <= 0 || i < 0) return STALE;
    for (int child=0;child<32;++child)
        if (child != i && u->views[child].handle.id == id) forget_view(u,child);
    forget_view(u,i);
    return 0;
}
int64_t mn_image(void *ctx, int64_t id) {
    Ui *u = ctx;
    if (id <= 0 || image_slot(u,id) < 0) return STALE;
    WIDGET(u,0);
    nk_image(&u->nk,image_value(u,id));
    return 0;
}
int64_t mn_tooltip(void *ctx, const char *text) {
    Ui *u = ctx;
    if (u->popup || u->depth != 1) return STATE;
    if (!text_ok(text, 255)) return RANGE;
    WIDGET(u,(int)strlen(text));
    if (!u->nk.current->popup.active) nk_tooltip(&u->nk, text);
    return 0;
}
int64_t mn_theme(void *ctx, int64_t light) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    struct nk_color ink = light ? nk_rgb(24,41,59) : nk_rgb(231,239,252);
    struct nk_color paper = light ? nk_rgb(242,246,250) : nk_rgb(17,26,42);
    struct nk_color panel = light ? nk_rgb(221,231,240) : nk_rgb(35,50,73);
    struct nk_color hover = light ? nk_rgb(191,218,227) : nk_rgb(49,76,99);
    struct nk_color accent = light ? nk_rgb(0,114,106) : nk_rgb(75,222,197);
    struct nk_color colors[NK_COLOR_COUNT];
    for (int i=0; i<NK_COLOR_COUNT; ++i) colors[i]=panel;
    colors[NK_COLOR_TEXT]=colors[NK_COLOR_EDIT_CURSOR]=ink;
    colors[NK_COLOR_WINDOW]=paper;
    colors[NK_COLOR_BUTTON_HOVER]=colors[NK_COLOR_TOGGLE_HOVER]=hover;
    colors[NK_COLOR_BUTTON_ACTIVE]=colors[NK_COLOR_SELECT_ACTIVE]=hover;
    colors[NK_COLOR_SLIDER_CURSOR]=colors[NK_COLOR_SLIDER_CURSOR_HOVER]=accent;
    colors[NK_COLOR_SLIDER_CURSOR_ACTIVE]=colors[NK_COLOR_TOGGLE_CURSOR]=accent;
    colors[NK_COLOR_CHART_COLOR]=colors[NK_COLOR_SCROLLBAR_CURSOR]=accent;
    colors[NK_COLOR_CHART_COLOR_HIGHLIGHT]=ink;
    nk_style_from_table(&u->nk,colors);
    u->nk.style.window.padding = nk_vec2(18,12);
    u->nk.style.window.spacing = nk_vec2(8,7);
    u->nk.style.button.rounding = 5;
    u->nk.style.button.border = 0;
    return 0;
}
int64_t mn_style(void *ctx, int64_t rgb, int64_t height) {
    Ui *u = ctx;
    if (!style_scope(u)) return STATE;
    if (height < 8 || height > 64 || rgb < 0 || rgb > 0xffffff) return RANGE;
    if (u->styles == 32 || u->nk.stacks.fonts.head >= NK_FONT_STACK_SIZE) return SPACE;
    struct nk_user_font *font = &u->overrides[u->styles++];
    *font = u->fonts[u->font].font;
    font->height = (float)height;
    struct nk_color color = nk_rgb((int)(rgb>>16), (int)((rgb>>8)&255), (int)(rgb&255));
    if (!nk_style_push_color(&u->nk, &u->nk.style.text.color, color)) return SPACE;
    if (!nk_style_push_font(&u->nk, font)) { nk_style_pop_color(&u->nk); return SPACE; }
    u->rows[u->depth+1] = u->rows[u->depth];
    u->stack[u->depth++] = STYLE;
    return 0;
}
#include "desktop.h"
#include "drawing.h"
