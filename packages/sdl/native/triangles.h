/* Packed, native-order XY UV RGBA8 with absolute uint32 indices.
   Copy out of byte buffers to avoid alignment and aliasing assumptions. */
typedef struct {
    float x, y, u, v;
    Uint8 rgba[4];
} MsdlVertex;
_Static_assert(sizeof(MsdlVertex) == 20, "packed SDL vertex");

static bool unpack(SDL_Vertex *out, const Uint8 *vertices, int64_t vertex_count,
                   const Uint8 *indices, double sx, double sy) {
    Uint32 i;
    MsdlVertex p;
    memcpy(&i, indices, sizeof i);
    if (i >= vertex_count) return false;
    memcpy(&p, vertices + (size_t)i * sizeof p, sizeof p);
    double x = p.x*sx, y = p.y*sy;
    if (!(x >= -262144 && x <= 262144 && y >= -262144 && y <= 262144 &&
          p.u >= 0 && p.u <= 1 && p.v >= 0 && p.v <= 1)) return false;
    out->position = (SDL_FPoint){(float)x, (float)y};
    out->tex_coord = (SDL_FPoint){p.u, p.v};
    out->color = (SDL_FColor){p.rgba[0]/255.f, p.rgba[1]/255.f,
                              p.rgba[2]/255.f, p.rgba[3]/255.f};
    return true;
}

int64_t msdl_triangles(void *handle, int64_t id, void *vertices, int64_t vb,
                       void *indices, int64_t ib, int64_t first, int64_t count,
                       double x, double y, double width, double height,
                       double sx, double sy) {
    MsdlTexture **link = lookup(handle,id);
    if (!link) return -1;
    if (!vertices || !indices || vb <= 0 || vb > 16777216 || vb%20 ||
        ib <= 0 || ib > 16777216 || ib%4 || first < 0 || count <= 0 ||
        first%3 || count%3 || count > ib/4 || first > ib/4-count ||
        !(sx > 0 && sx <= 16 && sy > 0 && sy <= 16 &&
          x >= -65536 && x <= 65536 && y >= -65536 && y <= 65536 &&
          width >= 0 && width <= 131072 && height >= 0 && height <= 131072))
        return failed("invalid triangle range, clip or scale");

    const Uint8 *src = (const Uint8 *)indices + 4*first;
    SDL_Vertex chunk[384];
    for (int64_t i = 0; i < count; ++i)
        if (!unpack(chunk, vertices, vb/20, src + 4*i, sx, sy))
            return failed("invalid vertex or index");

    SDL_Renderer *r = ((MsdlWindow *)handle)->renderer;
    SDL_Texture *texture = (*link)->image;
    int pw, ph;
    if (!SDL_GetRenderOutputSize(r, &pw, &ph)) return failed(SDL_GetError());
    double left = SDL_max(0.0, x*sx), top = SDL_max(0.0, y*sy);
    double right = SDL_min((double)pw, (x+width)*sx);
    double bottom = SDL_min((double)ph, (y+height)*sy);
    if (left >= right || top >= bottom) return 0;
    SDL_Rect clip = {(int)left,(int)top,
                     (int)right + (right > (int)right) - (int)left,
                     (int)bottom + (bottom > (int)bottom) - (int)top};
    SDL_Rect prior;
    float rx, ry, red, green, blue, alpha;
    SDL_ScaleMode mode;
    bool clipped = SDL_RenderClipEnabled(r);
    if (!SDL_GetRenderScale(r,&rx,&ry) || !SDL_GetRenderClipRect(r,&prior) ||
        !SDL_GetTextureColorModFloat(texture,&red,&green,&blue) ||
        !SDL_GetTextureAlphaModFloat(texture,&alpha) ||
        !SDL_GetTextureScaleMode(texture,&mode)) return failed(SDL_GetError());
    int64_t status = 0;
    if (!SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST) ||
        !SDL_SetRenderScale(r,1,1) || !SDL_SetRenderClipRect(r,&clip))
        status = failed(SDL_GetError());
    for (int64_t base = 0; !status && base < count; base += 384) {
        int n = (int)SDL_min(count-base,384);
        for (int i=0; i<n; ++i)
            unpack(&chunk[i], vertices, vb/20, src + 4*(base+i), sx, sy);
        if (!SDL_RenderGeometry(r,texture,chunk,n,NULL,0)) status = failed(SDL_GetError());
    }
    /* Attempt every restoration and preserve the first diagnostic. */
    if (!SDL_SetRenderScale(r,rx,ry) && !status) status = failed(SDL_GetError());
    if (!SDL_SetRenderClipRect(r,clipped ? &prior : NULL) && !status) status = failed(SDL_GetError());
    if (!SDL_SetTextureScaleMode(texture,mode) && !status) status = failed(SDL_GetError());
    /* SDL's software rectangle fast path modulates the source texture. */
    if (!SDL_SetTextureColorModFloat(texture,red,green,blue) && !status) status = failed(SDL_GetError());
    if (!SDL_SetTextureAlphaModFloat(texture,alpha) && !status) status = failed(SDL_GetError());
    return status;
}
