/* Original five-bit rows. Lowercase uses small capitals. Slot 0 is solid;
   slots 1..95 are ASCII and slot 96 is U+00E9. Unprovided shapes use '?'. */
enum { GLYPHS = 96, ROWS = 7, TEX_WIDTH = 485, ATLAS_BYTES = TEX_WIDTH * ROWS * 4 };
static const unsigned char shapes[GLYPHS][ROWS] = {
    ['!'-32]={4,4,4,4,4,0,4}, ['?'-32]={14,17,1,2,4,0,4},
    ['.'-32]={0,0,0,0,0,0,4}, [','-32]={0,0,0,0,0,4,8},
    [':'-32]={0,4,0,0,4,0,0}, ['-'-32]={0,0,0,31,0,0,0},
    ['+'-32]={0,4,4,31,4,4,0}, ['/'-32]={1,1,2,4,8,16,16},
    ['='-32]={0,0,31,0,31,0,0},
    ['0'-32]={14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
    {14,17,1,6,8,16,31}, {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2},
    {31,16,16,30,1,1,30}, {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
    ['A'-32]={14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {15,16,16,16,16,16,15}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14}, {7,2,2,2,2,18,12}, {17,18,20,24,20,18,17},
    {16,16,16,16,16,16,31}, {17,27,21,21,17,17,17},
    {17,25,25,21,19,19,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13},
    {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30},
    {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10},
    {17,17,10,4,10,17,17}, {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    [95]={2,4,14,17,31,16,15}
};

typedef struct {
    struct nk_user_font font;
    unsigned char present[GLYPHS], pixels[ATLAS_BYTES];
    unsigned char *strokes;
    int first, count, fallback, width, height;
} Atlas;

static void reset_atlas(Atlas *a) {
    if (a->strokes) MN_FREE(a->strokes);
    memset(a,0,sizeof *a);
}

static int glyph_index(nk_rune rune) {
    return rune == 233 ? 95 : rune >= 32 && rune <= 126 ? (int)rune - 32 : -1;
}

static float text_width(nk_handle h, float height, const char *s, int len) {
    (void)h;
    return nk_utf_len(s, len) * height * 0.75f;
}

static void glyph(nk_handle h, float height, struct nk_user_font_glyph *out,
                  nk_rune rune, nk_rune next) {
    (void)next;
    const Atlas *a = h.ptr;
    if (a->strokes) {
        int i = (int)rune - a->first;
        if (i < 0 || i >= a->count || !a->present[i]) i = a->fallback;
        int size = (int)a->font.height;
        int x = ((i+1)%16)*size, y = ((i+1)/16)*size;
        out->uv[0] = nk_vec2((x+0.5f)/a->width,(y+0.5f)/a->height);
        out->uv[1] = nk_vec2((x+size-0.5f)/a->width,(y+size-0.5f)/a->height);
    } else {
        int i = glyph_index(rune);
        if (i < 0 || !a->present[i]) i = '?' - 32;
        out->uv[0] = nk_vec2((float)(i+1) / 97, 0);
        out->uv[1] = nk_vec2((float)(i+2) / 97, 1);
    }
    out->offset = nk_vec2(0, 0);
    out->width = height * 0.625f;
    out->height = height;
    out->xadvance = height * 0.75f;
}

static int bake(Atlas *a, const unsigned char *rows, int height) {
    reset_atlas(a);
    a->width = TEX_WIDTH;
    a->height = ROWS;
    memset(a->pixels, 255, sizeof a->pixels);
    for (int i = 0; i < GLYPHS; ++i) {
        const unsigned char *src = rows ? rows + ROWS * i :
            shapes[i >= 'a'-32 && i <= 'z'-32 ? i-32 : i];
        for (int y = 0; y < ROWS; ++y) {
            if (src[y] > 31) return 0;
            if (src[y] || !i) a->present[i] = 1;
            for (int x = 0; x < 5; ++x)
                a->pixels[4*(y*TEX_WIDTH + 5*(i+1) + x)+3] = (src[y] & (16>>x)) ? 255 : 0;
        }
    }
    if (!a->present['?'-32]) return 0;
    a->font.userdata = nk_handle_ptr(a);
    a->font.height = (float)height;
    a->font.width = text_width;
    a->font.query = glyph;
    a->font.texture = nk_handle_id(identity());
    return a->font.texture.id > 0;
}
