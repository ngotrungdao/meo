/* Inputs share the canvas's local coordinate system and budget. */
static int canvas_box(Ui *u, double x, double y, double w, double h, struct nk_rect *r) {
    if (!box(0,0,w,h) || !coord(x,u->canvas.x) || !coord(y,u->canvas.y) ||
        u->canvas.x+x+w>32767 || u->canvas.y+y+h>32767) return RANGE;
    *r = nk_rect(u->canvas.x+(float)x,u->canvas.y+(float)y,(float)w,(float)h);
    return 0;
}
int64_t mn_nine(void *ctx, int64_t image, int64_t l, int64_t t, int64_t r, int64_t b,
                double x, double y, double w, double h, int64_t color) {
    Ui *u = ctx;
    struct nk_nine_slice slice;
    int status = slice_of(u,image,l,t,r,b,&slice);
    if (status) return status;
    struct nk_rect rect;
    if (canvas_box(u,x,y,w,h,&rect) || w<=l+r || h<=t+b) return RANGE;
    status = draw_room(u,color,0);
    if (status) return status;
    nk_draw_nine_slice(nk_window_get_canvas(&u->nk),rect,&slice,tint(color));
    return 0;
}
int64_t mn_divider(void *ctx, int64_t color, int64_t rounded) {
    Ui *u = ctx;
    if (!valid_color(color)) return RANGE;
    int status = reserve(u,0);
    if (status) return status;
    nk_rule_horizontal(&u->nk,tint(color),!!rounded);
    return 0;
}
int64_t mn_gradient(void *ctx, double x, double y, double w, double h,
                    int64_t tl, int64_t tr, int64_t br, int64_t bl) {
    Ui *u = ctx;
    struct nk_rect rect;
    if (canvas_box(u,x,y,w,h,&rect) || !valid_color(tr) || !valid_color(br) || !valid_color(bl))
        return RANGE;
    int status = draw_room(u,tl,0);
    if (status) return status;
    nk_fill_rect_multi_color(nk_window_get_canvas(&u->nk),rect,tint(tl),tint(tr),tint(br),tint(bl));
    return 0;
}
int64_t mn_rounded(void *ctx, double x, double y, double w, double h,
                   int64_t radius, int64_t width, int64_t color) {
    Ui *u = ctx;
    struct nk_rect rect;
    if (canvas_box(u,x,y,w,h,&rect) || radius<0 || radius>w/2 || radius>h/2 ||
        width<0 || width>32) return RANGE;
    int status = draw_room(u,color,0);
    if (status) return status;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    if (width) nk_stroke_rect(out,rect,(float)radius,(float)width,tint(color));
    else nk_fill_rect(out,rect,(float)radius,tint(color));
    return 0;
}
int64_t mn_arc(void *ctx, double x, double y, int64_t radius, double start, double end,
               int64_t width, int64_t color) {
    Ui *u = ctx;
    if (!coord(x,u->canvas.x) || !coord(y,u->canvas.y) || radius<1 || radius>8192 ||
        !(start>=0 && start<end && end<=360) || width<0 || width>32) return RANGE;
    int status = draw_room(u,color,0);
    if (status) return status;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    float cx = u->canvas.x+(float)x, cy = u->canvas.y+(float)y;
    float a=(float)(start*NK_PI/180), b=(float)(end*NK_PI/180);
    if (width) nk_stroke_arc(out,cx,cy,(float)radius,a,b,(float)width,tint(color));
    else nk_fill_arc(out,cx,cy,(float)radius,a,b,tint(color));
    return 0;
}
int64_t mn_shape(void *ctx, int64_t curve, double ax, double ay, double bx, double by,
                 double cx, double cy, double dx, double dy, int64_t width, int64_t color) {
    Ui *u = ctx;
    float x=u->canvas.x, y=u->canvas.y;
    if (!coord(ax,x) || !coord(ay,y) || !coord(bx,x) || !coord(by,y) ||
        !coord(cx,x) || !coord(cy,y) || !coord(dx,x) || !coord(dy,y) ||
        width<(curve ? 1 : 0) || width>32) return RANGE;
    int status = draw_room(u,color,0);
    if (status) return status;
    struct nk_command_buffer *out = nk_window_get_canvas(&u->nk);
    if (curve) nk_stroke_curve(out,x+ax,y+ay,x+bx,y+by,x+cx,y+cy,x+dx,y+dy,(float)width,tint(color));
    else if (width) nk_stroke_triangle(out,x+ax,y+ay,x+bx,y+by,x+cx,y+cy,(float)width,tint(color));
    else nk_fill_triangle(out,x+ax,y+ay,x+bx,y+by,x+cx,y+cy,tint(color));
    return 0;
}
