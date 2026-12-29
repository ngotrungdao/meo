/* Meo colors are RRGGBBAA, independent of host byte order. */
static int valid_color(int64_t c) { return c >= 0 && c <= UINT32_MAX; }
static int64_t packed(struct nk_color c) {
    return ((int64_t)c.r<<24) | (c.g<<16) | (c.b<<8) | c.a;
}
static int unit_channel(double x) { return x >= 0 && x <= 1; }
static int color_byte(double x) { return (int)(NK_CLAMP(0.0,x,1.0)*255+0.5); }

int64_t mn_tinted(void *ctx, int64_t id, int64_t color) {
    Ui *u = ctx;
    if (id <= 0 || image_slot(u,id)<0) return STALE;
    if (!valid_color(color)) return RANGE;
    WIDGET(u,0);
    nk_image_color(&u->nk,image_value(u,id),tint(color));
    return 0;
}

int64_t mn_pack(double x, double y, double z, double alpha, int64_t hsv) {
    if (!unit_channel(x) || !unit_channel(y) || !unit_channel(z) || !unit_channel(alpha))
        return RANGE;
    if (hsv) {
        struct nk_colorf c = nk_hsva_colorf((float)x,(float)y,(float)z,(float)alpha);
        x = c.r; y = c.g; z = c.b;
    }
    return packed(nk_rgba(color_byte(x),color_byte(y),color_byte(z),color_byte(alpha)));
}
struct MnChannels mn_unpack(int64_t color, int64_t hsv) {
    if (!valid_color(color)) return (struct MnChannels){.status=RANGE};
    struct nk_color c = tint(color);
    if (!hsv) return (struct MnChannels){0,c.r/255.0,c.g/255.0,c.b/255.0,c.a/255.0};
    float h,s,v,a;
    nk_color_hsva_f(&h,&s,&v,&a,c);
    return (struct MnChannels){0,h,s,v,a};
}
int64_t mn_hex(const char *hex) {
    if (!hex) return RANGE;
    if (*hex == '#') ++hex;
    size_t len = strlen(hex);
    if (len != 6 && len != 8) return RANGE;
    for (size_t i=0;i<len;++i)
        if (!strchr("0123456789abcdefABCDEF",hex[i])) return RANGE;
    return packed(len == 6 ? nk_rgb_hex(hex) : nk_rgba_hex(hex));
}
int64_t mn_color_text(int64_t value, int64_t mode, void *bytes, int64_t capacity) {
    char hex[9];
    const char *src = hex;
    if (mode == 2) {
        if (value < 0 || value >= NK_COLOR_COUNT) return RANGE;
        src = nk_style_get_color_by_name((enum nk_style_colors)value);
    } else {
        if (!valid_color(value)) return RANGE;
        nk_color_hex_rgba(hex,tint(value));
        if (!mode) hex[6] = 0;
    }
    int len = (int)strlen(src);
    if (!bytes || capacity < len) return SPACE;
    memcpy(bytes,src,(size_t)len);
    return len;
}
int64_t mn_scale(int64_t color, double factor) {
    if (!valid_color(color) || !(factor >= 0 && factor <= 255)) return RANGE;
    struct nk_color c = tint(color);
    return packed(nk_rgba(color_byte(c.r*factor/255),color_byte(c.g*factor/255),
                          color_byte(c.b*factor/255),c.a));
}
int64_t mn_palette(void *ctx, void *bytes, int64_t capacity) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    if (!bytes || capacity != 4*NK_COLOR_COUNT) return RANGE;
    const uint8_t *p = bytes;
    struct nk_color colors[NK_COLOR_COUNT];
    for (int i=0;i<NK_COLOR_COUNT;++i,p+=4) colors[i]=nk_rgba(p[0],p[1],p[2],p[3]);
    nk_style_from_table(&u->nk,colors);
    return 0;
}
int64_t mn_default_style(void *ctx) {
    Ui *u = ctx;
    if (u->phase != IDLE) return STATE;
    nk_style_default(&u->nk);
    return 0;
}

/* Borrowed cursor records live in Ui and are detached by forget_view. */
int64_t mn_cursor(void *ctx, int64_t kind, int64_t image, int64_t x, int64_t y) {
    Ui *u = ctx;
    if (u->phase != IDLE && u->phase != LAYOUT) return STATE;
    if (kind < 0 || kind >= NK_CURSOR_COUNT) return RANGE;
    if (image <= 0 || image_slot(u,image)<0) return STALE;
    struct nk_image src = image_value(u,image);
    int w=src.region[2], h=src.region[3];
    if (w>256 || h>256 || x<0 || y<0 || x>=w || y>=h) return RANGE;
    u->cursors[kind] = (struct nk_cursor){src,nk_vec2((float)w,(float)h),nk_vec2((float)x,(float)y)};
    u->cursor_ids[kind] = (int)image;
    nk_style_load_cursor(&u->nk,(enum nk_style_cursor)kind,&u->cursors[kind]);
    return 0;
}
int64_t mn_cursor_select(void *ctx, int64_t kind) {
    Ui *u = ctx;
    if (u->phase != LAYOUT) return STATE;
    if (kind < 0 || kind >= NK_CURSOR_COUNT) return RANGE;
    return nk_style_set_cursor(&u->nk,(enum nk_style_cursor)kind) ? 0 : STALE;
}
int64_t mn_cursor_visible(void *ctx, int64_t show) {
    Ui *u = ctx;
    if (u->phase != IDLE && u->phase != LAYOUT) return STATE;
    if (show) nk_style_show_cursor(&u->nk);
    else nk_style_hide_cursor(&u->nk);
    return 0;
}

static int slice_of(Ui *u, int64_t image, int64_t l, int64_t t, int64_t r, int64_t b,
                    struct nk_nine_slice *out) {
    if (image <= 0 || image_slot(u,image)<0) return STALE;
    struct nk_image src = image_value(u,image);
    if (l<1 || t<1 || r<1 || b<1 || l>8192 || t>8192 || r>8192 || b>8192 ||
        l+r>=src.region[2] || t+b>=src.region[3]) return RANGE;
    *out = (struct nk_nine_slice){src,(nk_ushort)l,(nk_ushort)t,(nk_ushort)r,(nk_ushort)b};
    return 0;
}
int64_t mn_skin(void *ctx, int64_t mode, int64_t image, int64_t l, int64_t t, int64_t r, int64_t b) {
    Ui *u = ctx;
    if (!style_scope(u)) return STATE;
    struct nk_style_item item;
    if (!mode) item = nk_style_item_hide();
    else if (mode == 1) {
        if (image <= 0 || image_slot(u,image)<0) return STALE;
        item = nk_style_item_image(image_value(u,image));
    } else {
        struct nk_nine_slice slice;
        int status = slice_of(u,image,l,t,r,b,&slice);
        if (status) return status;
        item = nk_style_item_nine_slice(slice);
    }
    struct nk_style_button *s = &u->nk.style.button;
    struct nk_style_item *states[] = {&s->normal,&s->hover,&s->active};
    if (u->nk.stacks.style_items.head > NK_STYLE_ITEM_STACK_SIZE-3) return SPACE;
    for (int i=0;i<3;++i) {
        if (!nk_style_push_style_item(&u->nk,states[i],item)) {
            while (i-- > 0) nk_style_pop_style_item(&u->nk);
            return SPACE;
        }
    }
    u->rows[u->depth+1] = u->rows[u->depth];
    u->stack[u->depth++] = BUTTON_SKIN;
    return 0;
}
int64_t mn_button_layout(void *ctx, int64_t align, int64_t x, int64_t y) {
    Ui *u = ctx;
    if (!style_scope(u)) return STATE;
    if (align<0 || align>2 || x<0 || x>64 || y<0 || y>64) return RANGE;
    struct nk_style_button *s = &u->nk.style.button;
    if (!nk_style_push_vec2(&u->nk,&s->padding,nk_vec2((float)x,(float)y))) return SPACE;
    if (!nk_style_push_flags(&u->nk,&s->text_alignment,text_align[align])) {
        nk_style_pop_vec2(&u->nk);
        return SPACE;
    }
    u->rows[u->depth+1] = u->rows[u->depth];
    u->stack[u->depth++] = BUTTON_LAYOUT;
    return 0;
}
