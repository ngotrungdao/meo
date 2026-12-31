/* One paragraph, copied into the owner. Pixel buffers only live for a call.
   Cursor positions are UTF-8 offsets. Slot distinguishes visual affinities. */
enum { EDIT_BYTES=256, HISTORY=8, MAX_STOPS=2*EDIT_BYTES+2 };
enum { REFRESH, INSERT, LEFT_KEY, RIGHT_KEY, ERASE_LEFT, ERASE_RIGHT, SELECT_ALL,
       UNDO, REDO, POINTER, PREEDIT, HOME_KEY, END_KEY, UP_KEY, DOWN_KEY };
typedef struct { int n, caret, anchor, slot; char data[EDIT_BYTES+1]; } Revision;
typedef struct { int offset, x, y; } Stop;
typedef struct Editor {
    Revision versions[HISTORY+1];
    int at, last, count;
    Stop stops[MAX_STOPS];
} Editor;

static int cuts(const Revision *v, int *out) {
    int i=0, n=0;
    utf8proc_int32_t prev=0, state=0;
    while (i<v->n) {
        utf8proc_int32_t cp;
        int bytes = (int)utf8proc_iterate((const uint8_t *)v->data+i,v->n-i,&cp);
        if (bytes<1 || cp<32 || (cp>=127 && cp<=159)) return BAD_INPUT;
        if (!i || utf8proc_grapheme_break_stateful(prev,cp,&state)) out[n++]=i;
        prev=cp;
        i+=bytes;
    }
    out[n]=v->n;
    return n;
}

static int locate(const Editor *e, const Revision *v) {
    if (v->slot>=0 && v->slot<e->count && e->stops[v->slot].offset==v->caret) return v->slot;
    for (int i=0;i<e->count;++i) if (e->stops[i].offset==v->caret) return i;
    return -1;
}
static void move_cursor(Editor *e, Revision *v, int key, int extend, int x, int y) {
    int pos=locate(e,v);
    if (pos<0) return;
    if (key==LEFT_KEY && pos>0) --pos;
    if (key==RIGHT_KEY && pos+1<e->count) ++pos;
    if (key==HOME_KEY) pos=0;
    if (key==END_KEY) pos=e->count-1;
    if (key==POINTER || key==UP_KEY || key==DOWN_KEY) {
        Stop from=e->stops[pos];
        int best=INT_MAX;
        for (int i=0;i<e->count;++i) {
            Stop s=e->stops[i];
            if ((key==UP_KEY && s.y>=from.y) || (key==DOWN_KEY && s.y<=from.y)) continue;
            int dist=abs(s.y-(key==POINTER ? y : from.y))*2048+abs(s.x-(key==POINTER ? x : from.x));
            if (dist<best) { pos=i; best=dist; }
        }
    }
    v->slot=pos;
    v->caret=e->stops[pos].offset;
    if (!extend) v->anchor=v->caret;
}

static int change(Editor *e, int key, const char *input, int len, int extend, int x, int y) {
    Revision *v=&e->versions[e->at];
    if (key==UNDO) { if (e->at) --e->at; return 0; }
    if (key==REDO) { if (e->at<e->last) ++e->at; return 0; }
    if (key==SELECT_ALL) { v->anchor=0; v->caret=v->n; v->slot=-1; return 0; }
    if (key==REFRESH || (key==PREEDIT && !len)) return 0;
    if (key!=INSERT && key!=PREEDIT && key!=ERASE_LEFT && key!=ERASE_RIGHT) {
        move_cursor(e,v,key,extend,x,y);
        return 0;
    }
    int a=v->caret, b=v->anchor;
    if (a>b) { int t=a; a=b; b=t; }
    int offsets[EDIT_BYTES+1], n=cuts(v,offsets);
    if (n<0) return n;
    if (a==b) {
        if (key==ERASE_LEFT) for (int j=0;j<n && offsets[j]<b;++j) a=offsets[j];
        if (key==ERASE_RIGHT) for (int j=n;j>0 && offsets[j]>a;--j) b=offsets[j];
    }
    if (a==b && !len) return 0;
    if (v->n-(b-a)+len>EDIT_BYTES) return LIMIT;
    Revision next=*v;
    memmove(next.data+a+len,v->data+b,(size_t)(v->n-b+1));
    memcpy(next.data+a,input,(size_t)len);
    next.n+=len-(b-a);
    n=cuts(&next,offsets);
    if (n<0) return n;
    /* Insertion or removal can merge a pair of surrounding clusters. */
    int index=0;
    while (index<n && offsets[index]<a+len) ++index;
    next.caret=offsets[index];
    next.anchor=key==PREEDIT ? a : next.caret;
    next.slot=-1;
    if (e->at==HISTORY) {
        memmove(e->versions,e->versions+1,HISTORY*sizeof(Revision));
        --e->at;
    }
    e->last=++e->at;
    e->versions[e->at]=next;
    return 0;
}

static int stop_at(Editor *e, int offset, int x, int y) {
    if (e->count) {
        Stop last=e->stops[e->count-1];
        if (last.offset==offset && last.y==y && last.x==x) return 0;
    }
    if (e->count==MAX_STOPS) return LIMIT;
    e->stops[e->count++]=(Stop){offset,x,y};
    return 0;
}

static void stripe(uint8_t *dst,int w,int left,int right,int top,int height,int caret) {
    for (int y=top;y<top+height;++y)
        for (int x=left<0?0:left;x<right && x<w;++x) {
            uint8_t *p=dst+4*(y*w+x);
            p[0]=caret ? 255 : 42; p[1]=caret ? 190 : 88; p[2]=caret ? 60 : 155; p[3]=255;
        }
}

/* The visual sequence comes from SheenBidi and HarfBuzz. Subdivide ligature
   advances only at grapheme boundaries, never inside a combining sequence. */
static int paint_row(Owner *o, Editor *e, const Revision *v, const int *cut,
                     int begin, int end, uint8_t *dst, int w, int top) {
    int h=(int)o->line.height;
    int lo=v->anchor<v->caret?v->anchor:v->caret, hi=v->anchor+v->caret-lo;
    int offsets[MAX_GLYPHS];
    for (int i=0;i<o->line.glyphs;++i) {
        int index=begin;
        while (index+1<end && cut[index+1]<=cut[begin]+(int)o->clusters[i]) ++index;
        offsets[i]=index;
    }
    for (int i=0;i<o->line.glyphs;) {
        int a=offsets[i], b=end, j=i+1;
        while (j<o->line.glyphs && offsets[j]==a) ++j;
        for (int k=0;k<o->line.glyphs;++k) if (offsets[k]>a && offsets[k]<b) b=offsets[k];
        int x=o->start[i], width=o->end[j-1]-x;
        for (int k=0;k<=b-a;++k) {
            int index=o->rtl[i]? b-k:a+k;
            int px=x+width*k/(b-a);
            if (stop_at(e,cut[index],px,top+h/2)) return LIMIT;
            if (k==b-a) break;
            int logical=cut[o->rtl[i]? index-1:index];
            if (logical>=lo && logical<hi) stripe(dst,w,px,x+width*(k+1)/(b-a),top,h,0);
        }
        i=j;
    }
    hb_raster_extents_t area;
    hb_raster_image_get_extents(o->mask,&area);
    const uint8_t *mask=hb_raster_image_get_buffer(o->mask);
    if (!mask || area.width!=o->line.width || area.height!=h || area.stride<area.width) return FAILED;
    for (int y=0;y<h;++y) for (int x=0;x<o->line.width;++x) {
        unsigned alpha=mask[(h-1-y)*area.stride+x];
        uint8_t *p=dst+4*((top+y)*w+x);
        for (int c=0;c<3;++c) p[c]=(uint8_t)(alpha+(255-alpha)*p[c]/255);
    }
    return 0;
}

static struct MfLine row(Owner *o, const Revision *v, int start, int end, int size) {
    char text[EDIT_BYTES+1];
    memcpy(text,v->data+start,(size_t)(end-start));
    text[end-start]=0;
    return mf_render(o,text,end-start,size,0);
}

static struct MfPage page(Owner *o, Editor *e, uint8_t *dst, int w, int h, int size) {
    Revision *v=&e->versions[e->at];
    int cut[EDIT_BYTES+1], n=cuts(v,cut);
    if (n<0) return (struct MfPage){.lines=n};
    for (int i=0;i<w*h;++i) {
        dst[4*i]=23; dst[4*i+1]=32; dst[4*i+2]=43; dst[4*i+3]=255;
    }
    int lines=0, top=0;
    e->count=0;
    if (!n) { stop_at(e,0,0,size/2); lines=1; }
    for (int begin=0;begin<n;) {
        int low=begin+1, high=n, best=begin;
        while (low<=high) {
            int mid=(low+high)/2;
            struct MfLine trial=row(o,v,cut[begin],cut[mid],size);
            if (trial.id<0 && trial.id!=LIMIT) return (struct MfPage){.lines=trial.id};
            if (trial.id>0 && trial.width<w) { best=mid; low=mid+1; }
            else high=mid-1;
        }
        if (best==begin) return (struct MfPage){.lines=LIMIT};
        struct MfLine line=row(o,v,cut[begin],cut[best],size);
        if (line.id<0) return (struct MfPage){.lines=line.id};
        if (top+line.height>h || line.width>=w) return (struct MfPage){.lines=LIMIT};
        int error=paint_row(o,e,v,cut,begin,best,dst,w,top);
        if (error) return (struct MfPage){.lines=error};
        ++lines;
        top+=(int)line.height+2;
        begin=best;
    }
    int slot=locate(e,v);
    if (slot<0) return (struct MfPage){.lines=BAD_INPUT};
    v->slot=slot;
    Stop caret=e->stops[slot];
    int y=caret.y-size/2;
    if (y<0) y=0;
    if (y+size>h) y=h-size;
    stripe(dst,w,caret.x,caret.x+2,y,size,1);
    return (struct MfPage){lines,v->caret,v->anchor,caret.x,caret.y};
}

struct MfPage mf_edit(void *owner, int64_t action, const char *input, int64_t length,
                      int64_t selecting, int64_t x, int64_t y, int64_t size, int64_t width,
                      int64_t height, void *pixels, int64_t capacity) {
    Owner *o=owner;
    if (!pixels || !input || length<0 || length>EDIT_BYTES || strlen(input)!=(size_t)length ||
        action<0 || action>DOWN_KEY || (length && action!=INSERT && action!=PREEDIT) ||
        x<0 || x>1024 || y<0 || y>512 || size<8 || size>64 || width<16 || width>1024 ||
        height<size || height>512 || capacity<width*height*4) return (struct MfPage){.lines=BAD_INPUT};
    Editor *e=MF_ALLOC(sizeof *e);
    if (!e) return (struct MfPage){.lines=FAILED};
    if (o->editor) *e=*o->editor;
    int status=change(e,(int)action,input,(int)length,!!selecting,(int)x,(int)y);
    struct MfPage result={.lines=status};
    if (!status) {
        Owner scratch={.font=o->font,.fallback=o->fallback};
        uint8_t *image=MF_ALLOC((size_t)(width*height*4));
        if (!image) result.lines=FAILED;
        else {
            result=page(&scratch,e,image,(int)width,(int)height,(int)size);
            if (result.lines>0) memcpy(pixels,image,(size_t)(width*height*4));
            MF_FREE(image);
        }
        if (scratch.mask) hb_raster_image_destroy(scratch.mask);
    }
    if (result.lines>0 && action!=PREEDIT) {
        MF_FREE(o->editor);
        o->editor=e;
    } else MF_FREE(e);
    return result;
}
int64_t mf_value(void *owner, int64_t selection, void *bytes, int64_t capacity) {
    Editor *e=((Owner *)owner)->editor;
    if (!e) return 0;
    Revision *v=&e->versions[e->at];
    int a=selection?v->anchor:0, b=selection?v->caret:v->n;
    if (a>b) { int tmp=a; a=b; b=tmp; }
    if (!bytes || capacity<b-a) return LIMIT;
    memcpy(bytes,v->data+a,(size_t)(b-a));
    return b-a;
}

/* Emit a 16-column RGBA grid compatible with Nuklear's fixed-cell atlas.
   Missing glyphs stay transparent so the selected fallback cell is used. */
int64_t mf_grid(void *owner, void *pixels, int64_t capacity, int64_t first,
                int64_t count, int64_t size) {
    Owner *o=owner;
    if (!pixels || size<8 || size>64 || first<32 || count<1 || count>96 ||
        first>0x110000-count || (first<=0xdfff && first+count>0xd800)) return BAD_INPUT;
    int w=(int)size*16, h=(int)size*((int)count/16+1);
    if (capacity!=4*w*h) return LIMIT;
    Owner scratch={.font=o->font,.fallback=o->fallback};
    uint8_t *out=MF_ALLOC((size_t)capacity);
    if (!out) return FAILED;
    int status=0;
    for (int i=1;i<=count;++i) {
        uint8_t text[5]={0};
        int rune=(int)first+i-1;
        if (rune==32 || (rune>=127 && rune<=159)) continue;
        int n=(int)utf8proc_encode_char(rune,text);
        struct MfLine line=mf_render(&scratch,(const char *)text,n,size,0);
        if (line.id==NO_GLYPH) continue;
        if (line.id<0) { status=(int)line.id; break; }
        hb_raster_extents_t area;
        hb_raster_image_get_extents(scratch.mask,&area);
        const uint8_t *src=hb_raster_image_get_buffer(scratch.mask);
        if (!src || !area.width || !area.height || area.stride<area.width) { status=FAILED; break; }
        int ox=i%16*(int)size, oy=i/16*(int)size;
        int draw=(int)(area.width*size/area.height);
        if (draw<1) draw=1;
        if (draw>size) draw=(int)size;
        ox+=((int)size-draw)/2;
        for (int y=0;y<size;++y) for (int x=0;x<draw;++x) {
            uint8_t *p=out+4*((oy+y)*w+ox+x);
            p[0]=p[1]=p[2]=255;
            p[3]=src[(area.height-1-y*area.height/size)*area.stride+x*area.width/draw];
        }
    }
    if (!status) memcpy(pixels,out,(size_t)capacity);
    if (scratch.mask) hb_raster_image_destroy(scratch.mask);
    MF_FREE(out);
    return status;
}
