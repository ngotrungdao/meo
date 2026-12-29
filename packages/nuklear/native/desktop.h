/* Logical windows share one context, event stream and output. */
int64_t mn_panel(void *ctx, const char *title, double x, double y, double w, double h) {
    return open_window(ctx,title,x,y,w,h,NK_WINDOW_MOVABLE | NK_WINDOW_SCALABLE | NK_WINDOW_CLOSABLE);
}

int64_t mn_window_action(void *ctx, const char *title, int64_t op, double x, double y, double w, double h) {
    Ui *u = ctx;
    if (!text_ok(title,NK_WINDOW_MAX_NAME-1) || !*title) return RANGE;
    struct nk_context *n = &u->nk;
    if (op == 0) return !!nk_window_is_closed(n,title);
    if (!nk_window_find(n,title)) return RANGE;
    if (op == 1) return !!nk_window_is_active(n,title);
    if (op == 2) return !!nk_window_is_collapsed(n,title);
    if (op == 6) return !!nk_window_is_hidden(n,title);
    if (u->phase != IDLE) return STATE;
    switch (op) {
    case 3:
        if (nk_window_is_hidden(n,title)) return STATE;
        nk_window_set_focus(n,title);
        break;
    case 7: case 8:
        if (nk_window_is_closed(n,title)) return STATE;
        nk_window_show(n,title,op == 7 ? NK_SHOWN : NK_HIDDEN);
        restore_visible_focus(n);
        break;
    case 4: nk_window_close(n,title); break;
    case 5:
        if (!box(x,y,w,h) || w < 96 || h < 64) return RANGE;
        nk_window_set_bounds(n,title,nk_rect((float)x,(float)y,(float)w,(float)h));
        break;
    default: return RANGE;
    }
    return 0;
}
struct MnRect mn_window_rect(void *ctx) {
    Ui *u = ctx;
    if (u->depth != 1) return (struct MnRect){0,0,-1,0};
    struct nk_rect b = nk_window_get_bounds(&u->nk);
    return (struct MnRect){b.x,b.y,b.w,b.h};
}
int64_t mn_scroll_to(void *ctx, int64_t x, int64_t y) {
    Ui *u = ctx;
    if (u->depth != 1) return STATE;
    if (x < 0 || x > 16384 || y < 0 || y > 16384) return RANGE;
    nk_window_set_scroll(&u->nk,(nk_uint)x,(nk_uint)y);
    return 0;
}
int64_t mn_free_layout(void *ctx, int64_t height, int64_t count) {
    Ui *u = ctx;
    if (u->depth >= 8 || u->list_height) return STATE;
    if (count < 1 || count > 96) return RANGE;
    int status = reserve_row(u,height);
    if (status) return status;
    nk_layout_space_begin(&u->nk,NK_STATIC,(float)height,(int)count);
    u->free_left = (int)count;
    u->rows[u->depth] = 0;
    u->stack[u->depth++] = FREE_LAYOUT;
    u->rows[u->depth] = 0;
    return 0;
}
int64_t mn_place(void *ctx, double x, double y, double w, double h) {
    Ui *u = ctx;
    if (!u->depth || u->stack[u->depth-1] != FREE_LAYOUT || u->rows[u->depth] || !u->free_left)
        return STATE;
    if (!box(x,y,w,h) || y+h > u->nk.current->layout->row.height) return RANGE;
    nk_layout_space_push(&u->nk,nk_rect((float)x,(float)y,(float)w,(float)h));
    --u->free_left;
    u->rows[u->depth] = 1;
    return 0;
}

static int push_panel(Ui *u, int kind) {
    u->stack[u->depth++] = kind;
    u->rows[u->depth] = 0;
    return 1;
}
int64_t mn_bar(void *ctx) {
    Ui *u = ctx;
    if (u->depth != 1 || u->menu_used || u->rows[1] ||
        u->nk.current->layout->at_y != u->nk.current->layout->bounds.y) return STATE;
    nk_menubar_begin(&u->nk);
    u->menu_used = 1;
    return push_panel(u,MENU_BAR);
}
/* Only value state crosses the call. The pinned tree helpers consume both
   pointers synchronously and use the same tree pop for every variant. */
int64_t mn_tree_row(void *ctx, const char *label, int64_t id, int64_t expanded, int64_t selected,
                    int64_t with_icon, int64_t image, int64_t external) {
    Ui *u = ctx;
    if (!style_scope(u) || u->list_height) return STATE;
    if (!text_ok(label,48) || !*label || (!external && (id<1 || id>INT_MAX))) return RANGE;
    if (with_icon && (image<=0 || image_slot(u,image)<0)) return STALE;
    WIDGET(u,(int)strlen(label));
    struct nk_context *n = &u->nk;
    struct nk_image icon = with_icon ? image_value(u,image) : nk_image_id(0);
    enum nk_collapse_states state = expanded ? NK_MAXIMIZED : NK_MINIMIZED;
    nk_bool on = selected>0;
    int open;
    if (external) {
        open = with_icon ? nk_tree_state_image_push(n,NK_TREE_NODE,icon,label,&state)
                         : nk_tree_state_push(n,NK_TREE_NODE,label,&state);
    } else if (selected>=0) {
        open = with_icon ? nk_tree_element_image_push_hashed(n,NK_TREE_NODE,icon,label,state,&on,"meo-tree",8,(int)id)
                         : nk_tree_element_push_hashed(n,NK_TREE_NODE,label,state,&on,"meo-tree",8,(int)id);
    } else {
        open = with_icon ? nk_tree_image_push_hashed(n,NK_TREE_NODE,icon,label,state,"meo-tree",8,(int)id)
                         : nk_tree_push_hashed(n,NK_TREE_NODE,label,state,"meo-tree",8,(int)id);
    }
    if (open) push_panel(u,TREE);
    return !!open + 2*!!on;
}
int64_t mn_tree(void *ctx, const char *label, int64_t id, int64_t expanded) {
    return mn_tree_row(ctx,label,id,expanded,-1,0,0,0);
}
int64_t mn_popup_at(void *ctx, const char *title, double x, double y, double w, double h,
                    double menu_w, double menu_h) {
    Ui *u = ctx;
    if (u->depth != 1 || u->popup) return STATE;
    if (!text_ok(title,48) || !box(x,y,w,h)) return RANGE;
    struct nk_rect b = nk_rect((float)x,(float)y,(float)w,(float)h);
    if (*title) {
        if (w < 48 || h < 32) return RANGE;
        WIDGET(u,(int)strlen(title));
        if (!nk_popup_begin(&u->nk,NK_POPUP_STATIC,title,NK_WINDOW_BORDER,b)) return 0;
        u->popup = DIALOG;
    } else {
        if (!(menu_w >= 48 && menu_w <= 8192 && menu_h >= 32 && menu_h <= 8192)) return RANGE;
        WIDGET(u,0);
        if (!nk_contextual_begin(&u->nk,0,nk_vec2((float)menu_w,(float)menu_h),b)) return 0;
        u->popup = CONTEXT_MENU;
    }
    return push_panel(u,u->popup);
}
/* Caller owns the highlighted index. Arrows wrap and Escape dismisses. */
int64_t mn_navigate(void *ctx, int64_t index, int64_t count) {
    Ui *u = ctx;
    if (!u->visible) return STATE;
    if (count < 1 || count > 1000000 || index < 0 || index >= count) return RANGE;
    if (u->disabled) return index;
    if (u->popup && u->action == ESCAPE_FIELD) return mn_dismiss(ctx) ? STATE : index;
    if (!u->popup && u->focus) return index;
    struct nk_input *in = &u->nk.input;
    if (nk_input_is_key_pressed(in,NK_KEY_UP)) return (index+count-1)%count;
    if (nk_input_is_key_pressed(in,NK_KEY_DOWN)) return (index+1)%count;
    if (nk_input_is_key_pressed(in,NK_KEY_TEXT_START)) return 0;
    if (nk_input_is_key_pressed(in,NK_KEY_TEXT_END)) return count-1;
    return index;
}
int64_t mn_item(void *ctx, const char *label, int64_t highlighted) {
    Ui *u = ctx;
    if (!u->popup || u->popup == TIP || u->stack[u->depth-1] != u->popup) return STATE;
    if (!text_ok(label,128) || !*label) return RANGE;
    WIDGET(u,(int)strlen(label));
    int hit = nk_select_label(&u->nk,label,NK_TEXT_LEFT,!!highlighted) != !!highlighted;
    if (u->action == ESCAPE_FIELD) { mn_dismiss(u); return 0; }
    if (hit || (highlighted && nk_input_is_key_pressed(&u->nk.input,NK_KEY_ENTER))) {
        mn_dismiss(u);
        return 1;
    }
    return 0;
}
