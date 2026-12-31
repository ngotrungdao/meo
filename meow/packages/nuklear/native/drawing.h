static struct nk_color tint(int64_t rgba) {
    return nk_rgba((int)(rgba>>24),(int)(rgba>>16)&255,(int)(rgba>>8)&255,(int)rgba&255);
}
int64_t mn_button_style(void *ctx, int64_t background, int64_t ink, int64_t rounding) {
    Ui *u = ctx;
    if (!style_scope(u)) return STATE;
    if (background < 0 || background > UINT32_MAX || ink < 0 || ink > UINT32_MAX ||
        rounding < 0 || rounding > 32) return RANGE;
    struct nk_context *n = &u->nk;
    struct nk_style_button *b = &n->style.button;
    if (n->stacks.style_items.head >= NK_STYLE_ITEM_STACK_SIZE) return SPACE;
    if (!nk_style_push_style_item(n,&b->normal,nk_style_item_color(tint(background)))) return SPACE;
    if (!nk_style_push_color(n,&b->text_normal,tint(ink))) {
        nk_style_pop_style_item(n);
        return SPACE;
    }
    if (!nk_style_push_float(n,&b->rounding,(float)rounding)) {
        nk_style_pop_color(n);
        nk_style_pop_style_item(n);
        return SPACE;
    }
    u->rows[u->depth+1] = u->rows[u->depth];
    u->stack[u->depth++] = BUTTON_STYLE;
    return 0;
}
int64_t mn_wrapped(void *ctx, const char *text) {
    Ui *u = ctx;
    if (!text_ok(text,1024)) return RANGE;
    WIDGET(u,(int)strlen(text));
    nk_label_wrap(&u->nk,text);
    return 0;
}
int64_t mn_icon_button(void *ctx, int64_t symbol, int64_t image, const char *text, int64_t enabled) {
    Ui *u = ctx;
    if (!text_ok(text,128) || symbol < 0 || symbol > NK_SYMBOL_MINUS || (!!symbol == !!image))
        return RANGE;
    if (image && image_slot(u,image) < 0) return STALE;
    WIDGET(u,(int)strlen(text));
    if (!enabled) disable(u);
    int hit;
    if (image) {
        struct nk_image icon = image_value(u,image);
        hit = *text ? nk_button_image_label(&u->nk,icon,text,NK_TEXT_LEFT) : nk_button_image(&u->nk,icon);
    } else {
        enum nk_symbol_type sym = (enum nk_symbol_type)symbol;
        hit = *text ? nk_button_symbol_label(&u->nk,sym,text,NK_TEXT_LEFT) : nk_button_symbol(&u->nk,sym);
    }
    if (!enabled) enable(u);
    return enabled && hit;
}
int64_t mn_series(void *ctx, void *bytes, int64_t capacity, int64_t count, int64_t series, int64_t bars) {
    Ui *u = ctx;
    if (!bytes || count < 2 || count > 64 || series < 1 || series > 4 ||
        series > NK_CHART_MAX_SLOT || series*count > capacity) return RANGE;
    WIDGET(u,0);
    enum nk_chart_type type = bars ? NK_CHART_COLUMN : NK_CHART_LINES;
    if (nk_chart_begin(&u->nk,type,(int)count,0,255)) {
        const struct nk_color colors[] = {nk_rgb(252,164,70),nk_rgb(100,151,255),nk_rgb(231,121,180)};
        for (int s=1;s<series;++s)
            nk_chart_add_slot_colored(&u->nk,type,colors[s-1],nk_rgb(255,255,255),(int)count,0,255);
        for (int i=0;i<count;++i)
            for (int s=0;s<series;++s)
                nk_chart_push_slot(&u->nk,((const uint8_t *)bytes)[s*count+i],s);
        nk_chart_end(&u->nk);
    }
    return 0;
}

int64_t mn_canvas(void *ctx) {
    Ui *u = ctx;
    if (u->depth >= 8) return STATE;
    WIDGET(u,0);
    struct nk_rect b, clip;
    if (!nk_widget(&b,&u->nk)) return 0;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    u->old_clip = out->clip;
    u->canvas = b;
    nk_unify(&clip,&out->clip,b.x,b.y,b.x+b.w,b.y+b.h);
    if (clip.w <= 0 || clip.h <= 0) return 0;
    nk_push_scissor(out,clip);
    return push_panel(u,CANVAS);
}
/* Check all arguments before consuming a command. All points use local
   coordinates and must also fit Nuklear's signed 16-bit command fields. */
static int draw_room(Ui *u, int64_t rgba, int bytes) {
    if (!u->depth || u->stack[u->depth-1] != CANVAS) return STATE;
    if (rgba < 0 || rgba > UINT32_MAX) return RANGE;
    if (u->canvas_ops >= 128 || u->text_bytes+bytes > 4096 ||
        u->nk.memory.allocated + 65536 > u->nk.memory.size) return SPACE;
    ++u->canvas_ops;
    u->text_bytes += bytes;
    return 0;
}
static int coord(double v, float origin) {
    return v >= -8192 && v <= 8192 && origin+v >= -32767 && origin+v <= 32767;
}
int64_t mn_draw(void *ctx, int64_t kind, double x, double y, double a, double b, int64_t width,
                int64_t rgba, const char *text, int64_t image) {
    Ui *u = ctx;
    float ox = u->canvas.x, oy = u->canvas.y;
    if (kind < 0 || kind > 4 || !coord(x,ox) || !coord(y,oy) || width < 0 || width > 32 ||
        !text_ok(text,255)) return RANGE;
    if (!kind) {
        if (!width || !coord(a,ox) || !coord(b,oy)) return RANGE;
    } else if (!box(0,0,a,b) || ox+x+a > 32767 || oy+y+b > 32767) return RANGE;
    if (kind == 4 && (image <= 0 || image_slot(u,image) < 0)) return STALE;
    int status = draw_room(u,rgba,(int)strlen(text));
    if (status) return status;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    struct nk_rect r = nk_rect(ox+(float)x,oy+(float)y,(float)a,(float)b);
    struct nk_color c = tint(rgba);
    switch (kind) {
    case 0: nk_stroke_line(out,r.x,r.y,ox+r.w,oy+r.h,(float)width,c); break;
    case 1:
        if (width) nk_stroke_rect(out,r,0,(float)width,c);
        else nk_fill_rect(out,r,0,c);
        break;
    case 2:
        if (width) nk_stroke_circle(out,r,(float)width,c);
        else nk_fill_circle(out,r,c);
        break;
    case 3: nk_draw_text(out,r,text,(int)strlen(text),u->nk.style.font,nk_rgba(0,0,0,0),c); break;
    case 4: {
        struct nk_image icon = image_value(u,image);
        nk_draw_image(out,r,&icon,c);
        break;
    }
    }
    return 0;
}
static int path_points(Ui *u, void *bytes, int64_t capacity, int64_t width, int64_t rgba, int closed) {
    if (!bytes || capacity < (width ? 8 : 12) || capacity > 128 || capacity%4 || width < 0 || width > 32)
        return RANGE;
    const uint8_t *src = bytes;
    float points[64];
    for (int i=0;i<capacity/2;++i) {
        int v = src[2*i] + 256*src[2*i+1];
        float origin = i%2 ? u->canvas.y : u->canvas.x;
        if (!coord(v,origin)) return RANGE;
        points[i] = origin+v;
    }
    /* The pinned converter fills a convex fan. Every other vertex must lie
       strictly on the same side of each edge, including the closing edge. */
    int n = (int)capacity/4;
    if (!width) {
        int direction = 0;
        for (int i=0; i<n; ++i) {
            int j = (i+1)%n;
            double x=points[2*i], y=points[2*i+1];
            for (int k=0;k<n;++k) {
                if (k==i || k==j) continue;
                double cross = (points[2*j]-x)*(points[2*k+1]-y) -
                               (points[2*j+1]-y)*(points[2*k]-x);
                if (!cross || (direction && direction*cross<0)) return RANGE;
                direction = cross>0 ? 1 : -1;
            }
        }
    }
    int status = draw_room(u,rgba,0);
    if (status) return status;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    if (!width) nk_fill_polygon(out,points,n,tint(rgba));
    else if (closed) nk_stroke_polygon(out,points,n,(float)width,tint(rgba));
    else nk_stroke_polyline(out,points,(int)capacity/4,(float)width,tint(rgba));
    return 0;
}
int64_t mn_path(void *ctx, void *bytes, int64_t capacity, int64_t width, int64_t rgba, int64_t closed) {
    if (width<1) return RANGE;
    return path_points(ctx,bytes,capacity,width,rgba,!!closed);
}
int64_t mn_polygon(void *ctx, void *bytes, int64_t capacity, int64_t rgba) {
    return path_points(ctx,bytes,capacity,0,rgba,1);
}
