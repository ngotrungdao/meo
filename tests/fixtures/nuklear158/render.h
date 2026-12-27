/* Package-owned CPU backend. Cell zero is the white texel for solid shapes.
   The immutable atlas and layout outlive every panel. */
static const unsigned char atlas[][7] = {
    {31,31,31,31,31,31,31}, {0}, {14,17,17,31,17,17,17}, {30,17,17,17,17,17,30},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {17,27,21,17,17,17,17},
    {31,16,16,30,16,16,31}, {14,17,17,17,17,17,14}, {0,0,14,1,15,17,15},
    {2,4,14,17,31,16,14}, {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2},
    {31,16,16,30,1,1,30}, {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}, {31,17,21,21,21,17,31}
};
static const nk_rune codes[] = {0, ' ', 'A', 'D', '0', '1', 'M', 'E', 'O', 'a', 233,
                                '2', '3', '4', '5', '6', '7', '8', '9'};
enum { CELLS = sizeof atlas / sizeof *atlas };
struct Vertex { float x, y, u, v; unsigned char rgba[4]; };

static float measure(nk_handle h, float height, const char *s, int len) {
    (void)h;
    return (float)nk_utf_len(s, len) * height * 0.75f;
}

static void glyph(nk_handle h, float height, struct nk_user_font_glyph *out,
                  nk_rune rune, nk_rune next) {
    (void)h;
    (void)next;
    int i = 1;
    while (i < CELLS - 1 && codes[i] != rune) ++i;
    out->uv[0] = nk_vec2((float)i / CELLS, 0);
    out->uv[1] = nk_vec2((float)(i + 1) / CELLS, 1);
    out->offset = nk_vec2(0, 0);
    out->width = height * 0.625f;
    out->height = height;
    out->xadvance = height * 0.75f;
}

static void setup_renderer(struct Panel *p) {
    static const struct nk_draw_vertex_layout_element layout[] = {
        {NK_VERTEX_POSITION, NK_FORMAT_FLOAT, offsetof(struct Vertex, x)},
        {NK_VERTEX_TEXCOORD, NK_FORMAT_FLOAT, offsetof(struct Vertex, u)},
        {NK_VERTEX_COLOR, NK_FORMAT_R8G8B8A8, offsetof(struct Vertex, rgba)},
        {NK_VERTEX_LAYOUT_END}
    };
    p->font.height = 16;
    p->font.width = measure;
    p->font.query = glyph;
    p->font.texture = nk_handle_id(1);
    p->config.tex_null.texture = p->font.texture;
    p->config.tex_null.uv = nk_vec2(0.5f / CELLS, 0.5f);
    p->config.global_alpha = 1;
    p->config.vertex_layout = layout;
    p->config.vertex_size = sizeof(struct Vertex);
    p->config.vertex_alignment = __alignof__(struct Vertex);
    p->config.circle_segment_count = 16;
    p->config.arc_segment_count = 16;
    p->config.curve_segment_count = 16;
}

static float side(const struct Vertex *a, const struct Vertex *b, float x, float y) {
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

static int bound(float x, int limit) {
    return !(x > 0) ? 0 : x < limit ? (int)x : limit;
}

/* The selected theme uses solid triangles and glyphs. No GPU or texture uploads. */
static void triangle(struct Panel *p, struct nk_rect clip, const struct Vertex *a,
                     const struct Vertex *b, const struct Vertex *c) {
    float area = side(a, b, c->x, c->y);
    if (area == 0) return;
    int x0 = bound(clip.x, WIDTH), x1 = bound(clip.x + clip.w, WIDTH);
    int y0 = bound(clip.y, HEIGHT), y1 = bound(clip.y + clip.h, HEIGHT);
    for (int y = y0; y < y1; ++y) {
        if ((y + 1 < a->y && y + 1 < b->y && y + 1 < c->y) ||
            (y > a->y && y > b->y && y > c->y)) continue;
        for (int x = x0; x < x1; ++x) {
            float u = side(b, c, x + 0.5f, y + 0.5f) / area;
            float v = side(c, a, x + 0.5f, y + 0.5f) / area;
            float w = 1 - u - v;
            if (u < 0 || v < 0 || w < 0) continue;
            int col = bound((u*a->u + v*b->u + w*c->u) * CELLS * 5, CELLS * 5 - 1);
            int row = bound((u*a->v + v*b->v + w*c->v) * 7, 6);
            if (!(atlas[col / 5][row] & (16 >> (col % 5)))) continue;
            memcpy(p->pixels[y][x], a->rgba, 3);
        }
    }
}

int panelPaint(struct Panel *p) {
    const struct nk_draw_command *cmd;
    const struct Vertex *v = p->blocks[1];
    const nk_draw_index *idx = p->blocks[2];
    size_t count = p->buffers[1].allocated / sizeof *v;
    size_t end = p->buffers[2].allocated / sizeof *idx;
    size_t pos = 0;
    int commands = 0;
    p->painted = 0;
    memset(p->pixels, 0, sizeof p->pixels);
    nk_draw_foreach(cmd, &p->context, &p->buffers[0]) {
        if (!cmd->elem_count) continue;
        if (cmd->texture.id != 1 || cmd->elem_count % 3 || cmd->elem_count > end - pos) return -1;
        ++commands;
        for (unsigned i = 0; i < cmd->elem_count; i += 3, pos += 3) {
            size_t a = idx[pos], b = idx[pos + 1], c = idx[pos + 2];
            if (a >= count || b >= count || c >= count) return -1;
            triangle(p, cmd->clip_rect, &v[a], &v[b], &v[c]);
        }
    }
    if (pos != end || !commands) return -1;
    PANEL_STEP(consumed);
    p->painted = 1;
    return commands;
}

/* Portable text transport for an optional external desktop presenter. */
int panelWrite(struct Panel *p) {
    if (!p->painted || printf("P3\n%d %d\n255\n", WIDTH, HEIGHT) < 0) return 0;
    for (int y = 0; y < HEIGHT; ++y) {
        for (int x = 0; x < WIDTH; ++x) {
            const unsigned char *rgb = p->pixels[y][x];
            if (printf("%d %d %d ", rgb[0], rgb[1], rgb[2]) < 0) return 0;
        }
        if (putchar('\n') == EOF) return 0;
    }
    return fflush(stdout) == 0;
}
