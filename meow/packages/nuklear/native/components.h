/* Submit immediate controls without exposing retained callback state. */
int64_t mn_link(void *ctx, const char *label, int64_t align, int64_t line,
                int64_t normal, int64_t hover, int64_t active) {
    Ui *u = ctx;
    if (!text_ok(label,255) || !*label || align<0 || align>2 || line<0 || line>2 ||
        !valid_color(normal) || !valid_color(hover) || !valid_color(active)) return RANGE;
    WIDGET(u,(int)strlen(label));
    struct nk_style_link style = u->nk.style.link;
    style.text_normal = tint(normal);
    style.text_hover = tint(hover);
    style.text_active = tint(active);
    style.underline = (enum nk_link_underline)line;
    return nk_link_label_styled(&u->nk,&style,label,text_align[align]);
}
int64_t mn_repeat(void *ctx, const char *label, int64_t enabled) {
    Ui *u = ctx;
    if (!text_ok(label,255)) return RANGE;
    WIDGET(u,(int)strlen(label));
    if (!nk_button_push_behavior(&u->nk,NK_BUTTON_REPEATER)) return SPACE;
    if (!enabled) disable(u);
    int hit = nk_button_label(&u->nk,label);
    if (!enabled) enable(u);
    nk_button_pop_behavior(&u->nk);
    return enabled && hit;
}
int64_t mn_swatch(void *ctx, int64_t color) {
    Ui *u = ctx;
    if (!valid_color(color)) return RANGE;
    WIDGET(u,0);
    return nk_button_color(&u->nk,tint(color));
}
int64_t mn_toggle(void *ctx, const char *label, int64_t value, int64_t side, int64_t align, int64_t radio) {
    Ui *u = ctx;
    if (!text_ok(label,255) || side<0 || side>2 || align<0 || align>2) return RANGE;
    WIDGET(u,(int)strlen(label));
    const nk_flags sides[] = {NK_WIDGET_LEFT,NK_WIDGET_CENTERED,NK_WIDGET_RIGHT};
    nk_bool on = !!value;
    if (radio) nk_radio_label_align(&u->nk,label,&on,sides[side],text_align[align]);
    else nk_checkbox_label_align(&u->nk,label,&on,sides[side],text_align[align]);
    return on;
}
struct MnNumber mn_knob(void *ctx, double low, double value, double high, double step,
                        int64_t heading, int64_t gap, int64_t enabled) {
    Ui *u = ctx;
    if (heading<NK_UP || heading>NK_LEFT || gap<0 || gap>=360)
        return (struct MnNumber){RANGE,0};
    return ticks_control(u,low,value,high,step,!!enabled,(int)heading,(int)gap);
}

static int icon_status(Ui *u, int64_t symbol, int64_t image) {
    if (symbol<0 || symbol>NK_SYMBOL_MINUS || (!!symbol == !!image)) return RANGE;
    if (image && image_slot(u,image)<0) return STALE;
    return 0;
}
int64_t mn_choice(void *ctx, const char *label, int64_t symbol, int64_t image,
                  int64_t align, int64_t selected, int64_t item) {
    Ui *u = ctx;
    if (item && (!u->popup || u->popup==TIP || u->stack[u->depth-1]!=u->popup)) return STATE;
    if (!text_ok(label,128) || align<0 || align>2) return RANGE;
    int status = icon_status(u,symbol,image);
    if (status) return status;
    WIDGET(u,(int)strlen(label));
    int next = image ? nk_select_image_label(&u->nk,image_value(u,image),label,text_align[align],!!selected)
                     : nk_select_symbol_label(&u->nk,(enum nk_symbol_type)symbol,label,text_align[align],!!selected);
    if (!item) return next;
    if (u->action==ESCAPE_FIELD) { mn_dismiss(u); return 0; }
    if (next!=!!selected || (selected && nk_input_is_key_pressed(&u->nk.input,NK_KEY_ENTER))) {
        mn_dismiss(u);
        return 1;
    }
    return 0;
}
int64_t mn_trigger(void *ctx, int64_t kind, const char *label, int64_t symbol,
                   int64_t image, int64_t color, int64_t icon_only, int64_t w, int64_t h) {
    Ui *u = ctx;
    if (u->popup || (u->depth!=1 && !(kind==MENU && u->depth==2 && u->stack[1]==MENU_BAR)))
        return STATE;
    if ((kind!=COMBO && kind!=MENU) || !text_ok(label,48) || (kind==MENU && !*label) ||
        w<48 || w>8192 || h<32 || h>8192) return RANGE;
    if (color != -1) {
        if (kind!=COMBO || !valid_color(color) || symbol || image) return RANGE;
    } else {
        int status = icon_status(u,symbol,image);
        if (status) return status;
    }
    WIDGET(u,(int)strlen(label));
    struct nk_context *n = &u->nk;
    struct nk_vec2 size = nk_vec2((float)w,(float)h);
    enum nk_symbol_type sym = (enum nk_symbol_type)symbol;
    struct nk_image img = image ? image_value(u,image) : nk_image_id(0);
    int open;
    if (kind == MENU) {
        if (image) open = icon_only ? nk_menu_begin_image(n,label,img,size)
                                    : nk_menu_begin_image_label(n,label,NK_TEXT_LEFT,img,size);
        else open = icon_only ? nk_menu_begin_symbol(n,label,sym,size)
                              : nk_menu_begin_symbol_label(n,label,NK_TEXT_LEFT,sym,size);
    } else if (color != -1) open = nk_combo_begin_color(n,tint(color),size);
    else if (image) open = icon_only ? nk_combo_begin_image(n,img,size)
                                     : nk_combo_begin_image_label(n,label,img,size);
    else open = icon_only ? nk_combo_begin_symbol(n,sym,size)
                          : nk_combo_begin_symbol_label(n,label,sym,size);
    if (!open) return 0;
    u->popup = (int)kind;
    return push_panel(u,u->popup);
}
struct MnScroll mn_popup_offsets(void *ctx, int64_t set, int64_t x, int64_t y) {
    Ui *u = ctx;
    if (!u->popup || u->popup==TIP || u->stack[u->depth-1]!=u->popup)
        return (struct MnScroll){.x=STATE};
    if (x<0 || x>16384 || y<0 || y>16384) return (struct MnScroll){.x=RANGE};
    if (set) nk_popup_set_scroll(&u->nk,(nk_uint)x,(nk_uint)y);
    nk_uint sx=0,sy=0;
    nk_popup_get_scroll(&u->nk,&sx,&sy);
    return (struct MnScroll){sx,sy};
}

int64_t mn_tip(void *ctx, const char *label, int64_t width, int64_t position, int64_t x, int64_t y) {
    Ui *u = ctx;
    if (u->depth!=1 || u->popup) return STATE;
    if (!text_ok(label,255) || (width ? (width<48 || width>8192) : !*label) ||
        position<0 || position>NK_BOTTOM_RIGHT || x < -8192 || x>8192 || y < -8192 || y>8192)
        return RANGE;
    WIDGET(u,(int)strlen(label));
    /* The pinned tooltip helper changes the parent panel type if another
       popup kept this window active and popup_begin refuses the tooltip. */
    if (u->nk.current->popup.active) return 0;
    struct nk_vec2 offset = nk_vec2((float)x,(float)y);
    enum nk_tooltip_pos pos = (enum nk_tooltip_pos)position;
    if (!width) {
        nk_tooltip_offset(&u->nk,label,pos,offset);
        return 0;
    }
    if (!nk_tooltip_begin_offset(&u->nk,(float)width,pos,offset)) return 0;
    u->popup = TIP;
    return push_panel(u,TIP);
}

/* Each slot is bounded independently and owned by the current panel. */
int64_t mn_chart_slot(void *ctx, int64_t add, int64_t count, int64_t bars, int64_t color, int64_t hover) {
    Ui *u = ctx;
    if (count<2 || count>64 || !valid_color(color) || !valid_color(hover)) return RANGE;
    enum nk_chart_type type = bars ? NK_CHART_COLUMN : NK_CHART_LINES;
    if (add) {
        if (!u->depth || u->stack[u->depth-1]!=CHART) return STATE;
        int slot = u->nk.current->layout->chart.slot;
        if (slot>=4 || slot>=NK_CHART_MAX_SLOT) return SPACE;
        nk_chart_add_slot_colored(&u->nk,type,tint(color),tint(hover),(int)count,0,255);
        return slot;
    }
    if (u->depth>=8) return STATE;
    WIDGET(u,0);
    if (!nk_chart_begin_colored(&u->nk,type,tint(color),tint(hover),(int)count,0,255)) return 0;
    return push_panel(u,CHART);
}
int64_t mn_chart_point(void *ctx, int64_t slot, int64_t value) {
    Ui *u = ctx;
    if (!u->depth || u->stack[u->depth-1]!=CHART) return STATE;
    struct nk_chart *c = &u->nk.current->layout->chart;
    if (value<0 || value>255 || slot<0 || slot>=c->slot ||
        c->slots[slot].index>=c->slots[slot].count) return RANGE;
    return nk_chart_push_slot(&u->nk,(float)value,(int)slot);
}
