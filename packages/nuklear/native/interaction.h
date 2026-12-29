/* Frame snapshots stay independent of widget consumption. A down/up pair in
   one input bracket retains both edges, even if the pointer moved between. */
struct MnKeys mn_keys(void *ctx, int64_t key) {
    Ui *u = ctx;
    if (u->phase != LAYOUT) return (struct MnKeys){.down=STATE};
    if (key < 0 || key >= KEY_COUNT) return (struct MnKeys){.down=RANGE};
    return u->keys[key];
}
struct MnPointer mn_pointer_state(void *ctx, int64_t button) {
    Ui *u = ctx;
    if (u->phase != LAYOUT) return (struct MnPointer){.down=STATE};
    if (button < 1 || button > NK_BUTTON_MAX) return (struct MnPointer){.down=RANGE};
    struct MnPointer p = u->buttons[button-1];
    p.cancelled = u->cancelled;
    p.x = u->pointer.pos.x;
    p.y = u->pointer.pos.y;
    p.previous_x = u->pointer.prev.x;
    p.previous_y = u->pointer.prev.y;
    p.wheel_x = u->pointer.scroll_delta.x;
    p.wheel_y = u->pointer.scroll_delta.y;
    return p;
}

static int inside(struct nk_rect b, double x, double y) {
    return NK_INBOX(x,y,b.x,b.y,b.w,b.h);
}
static struct nk_rect clipped_cell(Ui *u) {
    struct nk_rect b = nk_widget_bounds(&u->nk), clip = u->nk.current->layout->clip;
    struct nk_rect out;
    nk_unify(&out,&clip,b.x,b.y,b.x+b.w,b.y+b.h);
    return out;
}
struct MnHit mn_hit(void *ctx, int64_t button, int64_t widget,
                    double x, double y, double w, double h) {
    Ui *u = ctx;
    if (u->phase != LAYOUT) return (struct MnHit){.hovered=STATE};
    if (button < 1 || button > NK_BUTTON_MAX) return (struct MnHit){.hovered=RANGE};
    struct nk_rect b;
    if (widget) {
        if (!u->visible || !u->rows[u->depth]) return (struct MnHit){.hovered=STATE};
        if (!interactive(u)) return (struct MnHit){0};
        b = clipped_cell(u);
    } else {
        if (!(x >= -16777216 && x <= 16777216 && y >= -16777216 && y <= 16777216 &&
              w >= 0 && w <= 16777216 && h >= 0 && h <= 16777216))
            return (struct MnHit){.hovered=RANGE};
        b = nk_rect((float)x,(float)y,(float)w,(float)h);
    }
    if (u->cancelled) return (struct MnHit){0};
    struct MnPointer p = mn_pointer_state(ctx,button);
    int press = inside(b,p.press_x,p.press_y), any = 0;
    for (int i=0; i<NK_BUTTON_MAX; ++i) {
        struct MnPointer *q = &u->buttons[i];
        if (q->released && inside(b,q->release_x,q->release_y)) any = 1;
    }
    return (struct MnHit){inside(b,p.x,p.y), inside(b,p.previous_x,p.previous_y),
        p.pressed && press, p.released && inside(b,p.release_x,p.release_y), p.down && press, any};
}

int64_t mn_disabled(void *ctx) {
    Ui *u = ctx;
    if (!style_scope(u)) return STATE;
    disable(u);
    u->rows[u->depth+1] = u->rows[u->depth];
    u->stack[u->depth++] = DISABLED;
    return 0;
}

int64_t mn_focus_id(void *ctx) {
    Ui *u = ctx;
    if (u->phase != INPUT && u->phase != LAYOUT) return STATE;
    return u->focus == INT64_MAX ? 0 : u->focus;
}

/* Fields and non-editor stops share one identity space and submission order.
   Negative entries reserve the name but are skipped during traversal. */
int64_t mn_stop(void *ctx, int64_t id, int64_t enabled) {
    Ui *u = ctx;
    if (!u->visible || !u->rows[u->depth]) return STATE;
    if (id < 1 || id > INT_MAX) return RANGE;
    if (u->field_count >= 96) return SPACE;
    for (int i=0; i<u->field_count; ++i)
        if (u->fields[i] == id || u->fields[i] == -id) return STATE;
    struct nk_rect b = clipped_cell(u);
    int available = enabled && interactive(u) && b.w > 0 && b.h > 0;
    u->fields[u->field_count++] = available ? id : -id;
    struct MnPointer *p = &u->buttons[NK_BUTTON_LEFT];
    if (available && p->pressed && inside(b,p->press_x,p->press_y)) u->focus = id;
    if (u->focus != id) return 0;
    if (!available || u->action == ESCAPE_FIELD || u->cancelled) {
        u->focus = 0;
        return 0;
    }
    u->active = id;
    u->stop_focus = 1;
    u->original_bytes = u->selection_bytes = 0;
    return 1;
}
int64_t mn_focus_button(void *ctx, int64_t id, const char *label, int64_t enabled) {
    Ui *u = ctx;
    if (!text_ok(label,255)) return RANGE;
    int focused = (int)mn_stop(ctx,id,enabled);
    if (focused < 0) return focused;
    struct nk_rect b = nk_widget_bounds(&u->nk);
    int hit = (int)mn_button(ctx,label,enabled);
    if (hit < 0 || !focused) return hit;
    nk_stroke_rect(nk_window_get_canvas(&u->nk),b,2,2,u->nk.style.text.color);
    return hit || u->keys[ENTER_KEY].pressed || u->keys[SPACE_KEY].pressed;
}

int64_t mn_window_query(void *ctx, int64_t op) {
    Ui *u = ctx;
    if (u->phase != LAYOUT) return STATE;
    if (op == 0) return !!nk_window_is_any_hovered(&u->nk);
    if (op == 1) return !!nk_item_is_any_active(&u->nk);
    if (!u->visible) return STATE;
    if (op == 2) return !!nk_window_has_focus(&u->nk);
    if (op == 3) return !!nk_window_is_hovered(&u->nk);
    return RANGE;
}

struct MnRect mn_region(void *ctx, int64_t op, double x, double y, double w, double h) {
    Ui *u = ctx;
    if (!u->visible || (op && u->stack[u->depth-1] != FREE_LAYOUT))
        return (struct MnRect){.w=STATE};
    struct nk_rect b;
    if (!op) b = nk_window_get_content_region(&u->nk);
    else if (op == 1) b = nk_layout_space_bounds(&u->nk);
    else {
        if (!(x >= -16777216 && x <= 16777216 && y >= -16777216 && y <= 16777216 &&
              w >= 0 && w <= 16777216 && h >= 0 && h <= 16777216))
            return (struct MnRect){.w=RANGE};
        b = nk_rect((float)x,(float)y,(float)w,(float)h);
        if (op == 2) b = nk_layout_space_rect_to_screen(&u->nk,b);
        else if (op == 3) b = nk_layout_space_rect_to_local(&u->nk,b);
        else return (struct MnRect){.w=RANGE};
    }
    return (struct MnRect){b.x,b.y,NK_MAX(0,b.w),NK_MAX(0,b.h)};
}

int64_t mn_group(void *ctx, const char *id, const char *title) {
    Ui *u = ctx;
    if (!u->visible || u->depth >= 8 || u->list_height || u->stack[u->depth-1] == FREE_LAYOUT)
        return STATE;
    if (!text_ok(id,48) || !*id || !text_ok(title,48)) return RANGE;
    int status = reserve(u,(int)(strlen(id)+strlen(title)));
    if (status) return status;
    nk_flags flags = NK_WINDOW_BORDER | (*title ? NK_WINDOW_TITLE : 0);
    if (!nk_group_begin_titled(&u->nk,id,title,flags)) return 0;
    return push_panel(u,GROUP);
}
struct MnScroll mn_offsets(void *ctx, const char *id, int64_t set, int64_t x, int64_t y) {
    Ui *u = ctx;
    nk_uint sx = 0, sy = 0;
    if (!u->visible) return (struct MnScroll){.x=STATE};
    if (!text_ok(id,48) || x < 0 || x > 16384 || y < 0 || y > 16384)
        return (struct MnScroll){.x=RANGE};
    if (!*id) {
        if (set || u->depth != 1) return (struct MnScroll){.x=STATE};
        nk_window_get_scroll(&u->nk,&sx,&sy);
    } else {
        /* Even a read can create a persistent pair in the pinned table. */
        if (++u->offset_calls > 192 || u->nk.memory.allocated + 65536 > u->nk.memory.size) {
            mn_clear(u);
            return (struct MnScroll){.x=SPACE};
        }
        if (set) nk_group_set_scroll(&u->nk,id,(nk_uint)x,(nk_uint)y);
        nk_group_get_scroll(&u->nk,id,&sx,&sy);
    }
    return (struct MnScroll){sx,sy};
}
