/* Original monospaced stroke format. Never pass a borrowed font file
   to a parser or keep an input pointer after this call. Each slot has
   a segment count then four normalized bytes per segment (x0,y0,x1,y1).
   255 marks a missing glyph. Zero marks an intentional blank. */
static void paint_segment(Atlas *a, int cell, int size, const uint8_t *line) {
    int ox = cell%16*size, oy = cell/16*size;
    float scale = (size-3)/255.0f;
    float ax = 1+line[0]*scale, ay = 1+line[1]*scale;
    float dx = (line[2]-line[0])*scale, dy = (line[3]-line[1])*scale;
    float length2 = dx*dx+dy*dy;
    float radius = 0.5f+size/32.0f;
    for (int y=0;y<size;++y) for (int x=0;x<size;++x) {
        float t = length2 ? ((x-ax)*dx+(y-ay)*dy)/length2 : 0;
        t = NK_CLAMP(0,t,1);
        float px = x-ax-t*dx, py = y-ay-t*dy;
        float coverage = (radius*radius-px*px-py*py)/radius+0.5f;
        int alpha = (int)(255*NK_CLAMP(0,coverage,1));
        unsigned char *p = a->strokes+4*((oy+y)*a->width+ox+x)+3;
        if (*p < alpha) *p = (unsigned char)alpha;
    }
}

static int64_t publish_grid(Ui *u, Atlas *a, int size) {
    a->font.userdata = nk_handle_ptr(a);
    a->font.height = (float)size;
    a->font.width = text_width;
    a->font.query = glyph;
    a->font.texture = nk_handle_id(identity());
    if (!a->font.texture.id) { reset_atlas(a); return SPACE; }
    u->pending = a->font.texture.id;
    return u->pending;
}

int64_t mn_grid(void *ctx, void *bytes, int64_t capacity, int64_t first, int64_t count,
                int64_t fallback, int64_t size) {
    Ui *u = ctx;
    if (u->phase != IDLE || u->pending) return STATE;
    if (!bytes || count < 1 || count > GLYPHS || first < 32 || first > 0x110000-count ||
        (first <= 0xdfff && first+count > 0xd800) || fallback < first || fallback >= first+count ||
        size < 8 || size > 64) return RANGE;
    int width = (int)size*16, height = (int)size*((int)count/16+1);
    if (capacity != width*height*4) return RANGE;
    Atlas *a = &u->fonts[1-u->font];
    a->strokes = MN_ALLOC((size_t)capacity);
    if (!a->strokes) return SPACE;
    memcpy(a->strokes,bytes,(size_t)capacity);
    a->first = (int)first;
    a->count = (int)count;
    a->fallback = (int)(fallback-first);
    a->width = width;
    a->height = height;
    for (int i=0; i<=count; ++i) {
        int x = i%16*(int)size, y = i/16*(int)size;
        for (int j=0; j<size; ++j) {
            uint8_t *row = a->strokes + 4*((y+j)*width+x);
            if (!i) memset(row,255,4*(size_t)size);
            else for (int k=0; k<size; ++k)
                if (row[4*k+3]) a->present[i-1] = 1;
        }
        if (i && first+i-1 == 32) a->present[i-1] = 1;
    }
    if (!a->present[a->fallback] || fallback == 32) { reset_atlas(a); return INVALID; }
    return publish_grid(u,a,(int)size);
}

int64_t mn_strokes(void *ctx, void *bytes, int64_t capacity, int64_t first, int64_t count,
                   int64_t fallback, int64_t size) {
    Ui *u = ctx;
    if (u->phase != IDLE || u->pending) return STATE;
    if (!bytes || count < 1 || count > GLYPHS || first < 32 || first > 0x110000-count ||
        (first <= 0xdfff && first+count > 0xd800) || fallback < first || fallback >= first+count ||
        size < 8 || size > 64 || capacity < count || capacity > count*129) return RANGE;
    const uint8_t *p = bytes;
    int offsets[GLYPHS], pos = 0;
    for (int i=0;i<count;++i) {
        if (pos >= capacity) return INVALID;
        offsets[i] = pos;
        int n = p[pos++];
        if (n == 255) continue;
        if (n > 32) return INVALID;
        pos += 4*n;
    }
    int missing = (int)(fallback-first);
    if (pos != capacity || !p[offsets[missing]] || p[offsets[missing]] == 255) return INVALID;

    Atlas *a = &u->fonts[1-u->font];
    int width = 16*(int)size, height = ((int)count/16+1)*(int)size;
    unsigned char *pixels = MN_ALLOC((size_t)width*height*4);
    if (!pixels) return SPACE;
    a->strokes = pixels;
    a->first = (int)first;
    a->count = (int)count;
    a->fallback = missing;
    a->width = width;
    a->height = height;
    memset(pixels,255,(size_t)width*height*4);
    for (int i=0;i<width*height;++i)
        if (i%width >= size || i/width >= size) pixels[4*i+3] = 0;
    for (int i=0;i<count;++i) {
        int n = p[offsets[i]];
        if (n == 255) continue;
        a->present[i] = 1;
        for (int j=0;j<n;++j)
            paint_segment(a,i+1,(int)size,p+offsets[i]+1+j*4);
    }
    return publish_grid(u,a,(int)size);
}
