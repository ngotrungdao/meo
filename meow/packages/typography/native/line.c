/* The owner copies the font. Shaping borrows one logical UTF-8 line.
   Publish a new image only after layout and rasterization both succeed. */
#include "line.h"
#include <hb.h>
#include <hb-ot.h>
#include <hb-raster.h>
#include <SheenBidi/SheenBidi.h>
#include <stdatomic.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#define UTF8PROC_STATIC
#include <utf8proc.h>

#ifndef MF_ALLOC
#define MF_ALLOC(n) calloc(1,n)
#define MF_FREE(p) free(p)
#endif

enum { MAX_TEXT=1024, MAX_GLYPHS=2048, MAX_WIDTH=4096, MAX_HEIGHT=512 };
enum { BAD_INPUT=-1, LIMIT=-2, FAILED=-3, EXPIRED=-4, NO_GLYPH=-5 };
typedef struct {
    hb_font_t *font, *fallback;
    struct Editor *editor;
    hb_raster_image_t *mask;
    struct MfLine line;
    unsigned clusters[MAX_GLYPHS];
    int start[MAX_GLYPHS], end[MAX_GLYPHS], rtl[MAX_GLYPHS];
} Owner;

typedef struct { unsigned glyph, cluster; int x, y, start, end, rtl, fallback; } Placed;
typedef struct {
    SBScriptAgent scripts[MAX_TEXT];
    Placed items[MAX_GLYPHS];
    int count, runs;
    int64_t pen, left, right, top, bottom;
} Layout;

static atomic_uint serial;
static unsigned next_id(void) {
    unsigned n = atomic_load(&serial);
    while (n < UINT32_MAX) {
        if (atomic_compare_exchange_weak(&serial,&n,n+1)) return n+1;
    }
    return 0;
}
static int has_table(hb_face_t *face, hb_tag_t tag) {
    hb_blob_t *blob = hb_face_reference_table(face,tag);
    unsigned n = hb_blob_get_length(blob);
    hb_blob_destroy(blob);
    return n != 0;
}

uint8_t *mf_open(void *bytes, int64_t capacity, int64_t length) {
    if (!bytes || length < 12 || length > capacity || length > 16*1024*1024) return NULL;
    if (memcmp(bytes,"OTTO",4) && memcmp(bytes,"\0\1\0\0",4)) return NULL;
    hb_blob_t *blob = hb_blob_create_or_fail(bytes,(unsigned)length,HB_MEMORY_MODE_DUPLICATE,NULL,NULL);
    if (!blob) return NULL;
    hb_face_t *face = hb_face_create(blob,0);
    hb_blob_destroy(blob);
    Owner *out = NULL;
    if (hb_face_get_glyph_count(face) && has_table(face,HB_TAG('c','m','a','p')) &&
        (has_table(face,HB_TAG('g','l','y','f')) || has_table(face,HB_TAG('C','F','F',' ')) ||
         has_table(face,HB_TAG('C','F','F','2')))) {
        out = MF_ALLOC(sizeof *out);
        if (out) {
            out->font = hb_font_create(face);
            if (out->font == hb_font_get_empty()) {
                MF_FREE(out);
                out = NULL;
            } else hb_ot_font_set_funcs(out->font);
        }
    }
    hb_face_destroy(face);
    return (uint8_t *)out;
}
void mf_drop(uint8_t *owner) {
    Owner *o = (Owner *)owner;
    if (!o) return;
    if (o->mask) hb_raster_image_destroy(o->mask);
    if (o->fallback) hb_font_destroy(o->fallback);
    MF_FREE(o->editor);
    hb_font_destroy(o->font);
    MF_FREE(o);
}

int64_t mf_fallback(void *owner, void *bytes, int64_t capacity, int64_t length) {
    Owner *o = owner;
    Owner *other = (Owner *)mf_open(bytes,capacity,length);
    if (!other) return FAILED;
    if (o->fallback) hb_font_destroy(o->fallback);
    o->fallback = hb_font_reference(other->font);
    mf_drop((uint8_t *)other);
    return 0;
}

static int shape_span(Layout *l, Owner *o, hb_buffer_t *buf,
                      const char *text, int length, unsigned start, unsigned end,
                      SBScript script, int rtl, int fallback) {
    hb_font_t *font = fallback ? o->fallback : o->font;
    hb_buffer_reset(buf);
    hb_buffer_set_direction(buf,rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_set_script(buf,hb_script_from_iso15924_tag(SBScriptGetUnicodeTag(script)));
    hb_buffer_set_language(buf,hb_language_from_string("und",3));
    hb_buffer_set_flags(buf,HB_BUFFER_FLAG_REMOVE_DEFAULT_IGNORABLES);
    /* Supplying the full source preserves joining context and byte offsets. */
    hb_buffer_add_utf8(buf,text,length,start,(int)(end-start));
    if (!hb_buffer_allocation_successful(buf) || !hb_shape_full(font,buf,NULL,0,NULL) ||
        !hb_buffer_allocation_successful(buf)) return FAILED;
    unsigned n = hb_buffer_get_length(buf);
    if (n > (unsigned)(MAX_GLYPHS-l->count)) return LIMIT;
    const hb_glyph_info_t *info = hb_buffer_get_glyph_infos(buf,NULL);
    const hb_glyph_position_t *pos = hb_buffer_get_glyph_positions(buf,NULL);
    if (n && (!info || !pos)) return FAILED;
    /* Retry the complete script span, preserving joining and cluster boundaries. */
    for (unsigned i=0;i<n;++i) if (!info[i].codepoint) {
        if (fallback || !o->fallback) return NO_GLYPH;
        return shape_span(l,o,buf,text,length,start,end,script,rtl,1);
    }
    ++l->runs;
    for (unsigned i=0;i<n;++i) {
        unsigned gid = info[i].codepoint;
        int before = (int)l->pen;
        int64_t x = l->pen + pos[i].x_offset, y = pos[i].y_offset;
        l->pen += pos[i].x_advance;
        if (x < -MAX_WIDTH*64 || x > MAX_WIDTH*64 || y < -MAX_HEIGHT*64 || y > MAX_HEIGHT*64 ||
            l->pen < -MAX_WIDTH*64 || l->pen > MAX_WIDTH*64) return LIMIT;
        hb_glyph_extents_t ext;
        if (!hb_font_get_glyph_extents(font,gid,&ext)) return FAILED;
        int64_t left=x+ext.x_bearing, top=y+ext.y_bearing;
        if (left < l->left) l->left = left;
        if (top > l->top) l->top = top;
        if (left+ext.width > l->right) l->right = left+ext.width;
        if (top+ext.height < l->bottom) l->bottom = top+ext.height;
        if (l->pen > l->right) l->right = l->pen;
        if (l->right-l->left > MAX_WIDTH*64 || l->top-l->bottom > MAX_HEIGHT*64) return LIMIT;
        l->items[l->count++] = (Placed){ext.width && ext.height ? gid : 0, info[i].cluster,
            (int)x, (int)y, before, (int)l->pen, rtl, fallback};
    }
    return 0;
}

static int shape(Layout *l, Owner *o, const SBCodepointSequence *seq, SBLineRef line) {
    int status = FAILED;
    SBScriptLocatorRef scripts = SBScriptLocatorCreate();
    if (!scripts) return FAILED;
    hb_buffer_t *buf = hb_buffer_create();
    SBScriptLocatorLoadCodepoints(scripts,seq);
    unsigned ns = 0, end = 0;
    while (SBScriptLocatorMoveNext(scripts)) {
        const SBScriptAgent *a = SBScriptLocatorGetAgent(scripts);
        if (ns == MAX_TEXT || a->offset != end || !a->length || a->length > seq->stringLength-end)
            goto done;
        l->scripts[ns++] = *a;
        end += (unsigned)a->length;
    }
    if (end != seq->stringLength) goto done;

    /* UBA runs are already in visual order. Reverse the order of their
       script spans at odd levels. HarfBuzz handles direction within a span. */
    const SBRun *runs = SBLineGetRunsPtr(line);
    for (SBUInteger i=0;i<SBLineGetRunCount(line);++i) {
        const SBRun *r = &runs[i];
        int rtl = r->level & 1;
        for (unsigned j=0;j<ns;++j) {
            const SBScriptAgent *a = &l->scripts[rtl ? ns-j-1 : j];
            SBUInteger from = a->offset > r->offset ? a->offset : r->offset;
            SBUInteger to = a->offset+a->length;
            if (to > r->offset+r->length) to = r->offset+r->length;
            if (from >= to) continue;
            status = shape_span(l,o,buf,seq->stringBuffer,(int)seq->stringLength,
                                (unsigned)from,(unsigned)to,a->script,rtl,0);
            if (status) goto done;
        }
    }
    status = l->count ? 0 : BAD_INPUT;
done:
    hb_buffer_destroy(buf);
    SBScriptLocatorRelease(scripts);
    return status;
}

static int rasterize(Owner *o, const Layout *l, int rtl) {
    int left = -(int)((-l->left+63)/64), bottom = -(int)((-l->bottom+63)/64);
    int top = (int)((l->top+63)/64), right = (int)((l->right+63)/64);
    int w = right-left, h = top-bottom;
    if (w <= 0 || w > MAX_WIDTH || h <= 0 || h > MAX_HEIGHT) return LIMIT;
    hb_raster_draw_t *draw = hb_raster_draw_create_or_fail();
    if (!draw) return FAILED;
    hb_raster_extents_t area = {left,bottom,(unsigned)w,(unsigned)h,0};
    hb_raster_draw_set_extents(draw,&area);
    hb_raster_draw_set_scale_factor(draw,64,64);
    for (int i=0;i<l->count;++i) {
        const Placed *p = &l->items[i];
        if (!p->glyph) continue;
        hb_raster_draw_set_transform(draw,1,0,0,1,(float)p->x,(float)p->y);
        if (!hb_raster_draw_glyph_or_fail(draw,p->fallback ? o->fallback : o->font,p->glyph)) {
            hb_raster_draw_destroy(draw);
            return FAILED;
        }
    }
    hb_raster_image_t *image = hb_raster_draw_render(draw);
    hb_raster_draw_destroy(draw);
    if (!image) return FAILED;
    unsigned id = next_id();
    if (!id) { hb_raster_image_destroy(image); return LIMIT; }
    if (o->mask) hb_raster_image_destroy(o->mask);
    o->mask = image;
    o->line = (struct MfLine){id,w,h,top,l->count,l->runs,rtl};
    for (int i=0;i<l->count;++i) {
        o->clusters[i] = l->items[i].cluster;
        o->start[i] = l->items[i].start/64-left;
        o->end[i] = l->items[i].end/64-left;
        o->rtl[i] = l->items[i].rtl;
    }
    return 0;
}

struct MfLine mf_render(void *owner, const char *text, int64_t length, int64_t size, int64_t direction) {
    Owner *o = owner;
    if (!text || length < 1 || length > MAX_TEXT || strlen(text) != (size_t)length ||
        size < 8 || size > 128 || direction < 0 || direction > 2)
        return (struct MfLine){.id=BAD_INPUT};
    SBCodepointSequence seq = {SBStringEncodingUTF8,text,(SBUInteger)length};
    for (SBUInteger i=0;i<seq.stringLength;) {
        SBCodepoint c = SBCodepointSequenceGetCodepointAt(&seq,&i);
        if (c < 32 || (c >= 127 && c <= 159) || c == SBCodepointInvalid ||
            c == SBCodepointFaulty || c == 0x2028 || c == 0x2029)
            return (struct MfLine){.id=BAD_INPUT};
    }
    int status = FAILED;
    Layout *l = MF_ALLOC(sizeof *l);
    if (!l) return (struct MfLine){.id=FAILED};
    SBLevel base = direction ? (SBLevel)(direction-1) : SBLevelDefaultLTR;
    SBAlgorithmRef algo = SBAlgorithmCreate(&seq);
    SBParagraphRef para = algo ? SBAlgorithmCreateParagraph(algo,0,seq.stringLength,base) : NULL;
    SBLineRef line = para ? SBParagraphCreateLine(para,0,seq.stringLength) : NULL;
    if (line) {
        hb_font_set_scale(o->font,(int)size*64,(int)size*64);
        if (o->fallback) hb_font_set_scale(o->fallback,(int)size*64,(int)size*64);
        hb_font_extents_t ext;
        if (hb_font_get_h_extents(o->font,&ext)) {
            l->top = ext.ascender > 0 ? ext.ascender : 0;
            l->bottom = ext.descender < 0 ? ext.descender : 0;
            status = shape(l,o,&seq,line);
            if (!status) status = rasterize(o,l,SBParagraphGetBaseLevel(para)&1);
        }
        SBLineRelease(line);
    }
    if (para) SBParagraphRelease(para);
    if (algo) SBAlgorithmRelease(algo);
    MF_FREE(l);
    if (status) return (struct MfLine){.id=status};
    return o->line;
}

int64_t mf_cluster(void *owner, int64_t id, int64_t index) {
    Owner *o = owner;
    if (!o->mask || id != o->line.id) return EXPIRED;
    if (index < 0 || index >= o->line.glyphs) return BAD_INPUT;
    return o->clusters[index];
}
int64_t mf_pixels(void *owner, int64_t id, void *bytes, int64_t capacity) {
    Owner *o = owner;
    if (!o->mask || id != o->line.id) return EXPIRED;
    int64_t n = o->line.width*o->line.height*4;
    if (!bytes || capacity < n) return LIMIT;
    hb_raster_extents_t area;
    hb_raster_image_get_extents(o->mask,&area);
    const uint8_t *mask = hb_raster_image_get_buffer(o->mask);
    if (!mask || area.width != o->line.width || area.height != o->line.height ||
        area.stride < area.width) return FAILED;
    uint8_t *dst = bytes;
    memset(dst,255,(size_t)n);
    for (unsigned y=0;y<area.height;++y) {
        const uint8_t *row = mask+(area.height-1-y)*area.stride;
        for (unsigned x=0;x<area.width;++x) dst[4*(y*area.width+x)+3] = row[x];
    }
    return n;
}
#include "editor.h"
