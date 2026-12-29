int64_t mn_font(void *ctx) {
    Ui *u = ctx;
    return u->fonts[u->font].font.texture.id;
}
int64_t mn_bake(void *ctx, void *bytes, int64_t capacity, int64_t height) {
    Ui *u = ctx;
    if (u->phase != IDLE || u->pending) return STATE;
    if (height < 8 || height > 64 || !bytes || capacity != GLYPHS*ROWS) return RANGE;
    Atlas *a = &u->fonts[1-u->font];
    if (!bake(a, bytes, (int)height)) {
        memset(a, 0, sizeof *a);
        return INVALID;
    }
    u->pending = a->font.texture.id;
    return u->pending;
}
#include "strokes.h"
int64_t mn_atlas_size(void *ctx, int64_t id, int64_t vertical) {
    Ui *u = ctx;
    if (id <= 0 || (id != u->pending && id != mn_font(u))) return STALE;
    Atlas *a = &u->fonts[id == u->pending ? 1-u->font : u->font];
    return vertical ? a->height : a->width;
}
int64_t mn_atlas(void *ctx, int64_t id, void *bytes, int64_t capacity) {
    Ui *u = ctx;
    if (mn_atlas_size(u,id,0) < 0) return STALE;
    Atlas *a = &u->fonts[id == u->pending ? 1-u->font : u->font];
    int n = a->width*a->height*4;
    if (!bytes || capacity < n) return SPACE;
    memcpy(bytes,a->strokes ? a->strokes : a->pixels,(size_t)n);
    return n;
}
int64_t mn_commit(void *ctx, int64_t id, int64_t uploaded) {
    Ui *u = ctx;
    if (!u->pending || u->pending != id) return STALE;
    if (uploaded) {
        u->font = 1-u->font;
        nk_style_set_font(&u->nk, &u->fonts[u->font].font);
    }
    u->pending = 0;
    reset_atlas(&u->fonts[1-u->font]);
    return 0;
}
int64_t mn_measure(void *ctx, const char *text) {
    Ui *u = ctx;
    if (!text_ok(text, 1024)) return RANGE;
    const struct nk_user_font *font = u->nk.style.font;
    return (int64_t)(font->width(font->userdata, font->height, text, (int)strlen(text)) + 0.5f);
}
int64_t mn_has(void *ctx, int64_t rune) {
    Ui *u = ctx;
    if (rune < 0 || rune > 0x10ffff || (rune >= 0xd800 && rune <= 0xdfff)) return RANGE;
    Atlas *a = &u->fonts[u->font];
    int index = a->strokes ? (int)rune-a->first : glyph_index((nk_rune)rune);
    return index >= 0 && index < GLYPHS && a->present[index];
}

static int validate(Ui *u) {
    size_t nv = u->vertices.allocated / sizeof(Vertex);
    size_t ni = u->indices.allocated / sizeof(nk_draw_index);
    if (!nv || !ni || ni%3 || nv*sizeof(Vertex) != u->vertices.allocated ||
        ni*sizeof(nk_draw_index) != u->indices.allocated) return 0;
    const nk_draw_index *ids = u->indices.memory.ptr;
    for (size_t i = 0; i < ni; ++i) if (ids[i] >= nv) return 0;
    const struct nk_draw_command *cmd;
    size_t pos = 0;
    int count = 0;
    nk_draw_foreach(cmd, &u->nk, &u->commands) {
        if (!cmd->elem_count) continue;
        int id = cmd->texture.id;
        if (id <= 0 || (id != mn_font(u) && image_slot(u,id) < 0) ||
            cmd->elem_count % 3 || cmd->elem_count > ni-pos ||
            !(cmd->clip_rect.w >= 0 && cmd->clip_rect.h >= 0)) return 0;
        pos += cmd->elem_count;
        ++count;
    }
    return pos == ni ? count : 0;
}
static struct MnFrame discard(Ui *u, int code) {
    mn_clear(u);
    return (struct MnFrame){code,0,0,0};
}
struct MnFrame mn_convert(void *ctx, int64_t limit) {
    static const struct nk_draw_vertex_layout_element layout[] = {
        {NK_VERTEX_POSITION, NK_FORMAT_FLOAT, offsetof(Vertex, x)},
        {NK_VERTEX_TEXCOORD, NK_FORMAT_FLOAT, offsetof(Vertex, u)},
        {NK_VERTEX_COLOR, NK_FORMAT_R8G8B8A8, offsetof(Vertex, rgba)},
        {NK_VERTEX_LAYOUT_END}
    };
    Ui *u = ctx;
    if (u->phase != LAYOUT || u->depth || !u->window)
        return (struct MnFrame){STATE,0,0,0};
    if (limit < 1 || limit > OUTPUT) return discard(u,RANGE);
    if (u->nk.memory.needed > ARENA) return discard(u,SPACE);
    u->output = acquire(u->storage, ARENA, OUTPUT);
    if (!u->output) return discard(u,SPACE);
    nk_buffer_init_fixed(&u->commands, u->output, COMMANDS);
    nk_buffer_init_fixed(&u->vertices, u->output + COMMANDS, VERTICES);
    nk_buffer_init_fixed(&u->indices, u->output + COMMANDS + VERTICES, INDICES);
    struct nk_convert_config config = {0};
    config.vertex_layout = layout;
    config.vertex_size = sizeof(Vertex);
    config.vertex_alignment = __alignof__(Vertex);
    config.global_alpha = 1;
    config.tex_null.texture = nk_handle_id((int)mn_font(u));
    config.tex_null.uv = u->fonts[u->font].strokes ? nk_vec2(0.5f/16,0.5f/u->fonts[u->font].height)
                                                   : nk_vec2(0.5f / 97, 0.5f);
    config.circle_segment_count = config.arc_segment_count = config.curve_segment_count = 16;
    if (nk_convert(&u->nk, &u->commands, &u->vertices, &u->indices, &config) ||
        u->commands.needed + u->vertices.needed + u->indices.needed > (nk_size)limit)
        return discard(u,SPACE);
    u->batches = validate(u);
    if (!u->batches) return discard(u,INVALID);
    u->frame = identity();
    if (!u->frame) return discard(u,SPACE);
    u->phase = DRAW;
    return (struct MnFrame){u->frame, u->batches, (int64_t)(u->vertices.allocated/sizeof(Vertex)),
                            (int64_t)(u->indices.allocated/sizeof(nk_draw_index))};
}
struct MnBatch mn_batch(void *ctx, int64_t frame, int64_t index) {
    Ui *u = ctx;
    if (u->phase != DRAW || u->frame != frame) return (struct MnBatch){.image=STALE};
    if (index < 0 || index >= u->batches) return (struct MnBatch){.image=RANGE};
    const struct nk_draw_command *cmd;
    int64_t pos = 0;
    nk_draw_foreach(cmd, &u->nk, &u->commands) {
        if (!cmd->elem_count) continue;
        if (!index--) {
            struct nk_rect r = cmd->clip_rect;
            return (struct MnBatch){cmd->texture.id,pos,cmd->elem_count,r.x,r.y,r.w,r.h};
        }
        pos += cmd->elem_count;
    }
    return (struct MnBatch){.image=INVALID};
}
int64_t mn_copy(void *ctx, int64_t frame, int64_t indices, void *bytes, int64_t capacity) {
    Ui *u = ctx;
    if (u->phase != DRAW || u->frame != frame) return STALE;
    struct nk_buffer *b = indices ? &u->indices : &u->vertices;
    if (!bytes || capacity < 0 || b->allocated > (nk_size)capacity) return SPACE;
    memcpy(bytes, b->memory.ptr, b->allocated);
    return (int64_t)b->allocated;
}
