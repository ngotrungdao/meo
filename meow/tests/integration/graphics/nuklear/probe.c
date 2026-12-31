/* Compile the same implementation with a bounded native allocation ledger.
   No system allocator or callback escapes into the pinned implementation. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static size_t attempts, fail_at, live, peak, blocks;
static int persistent;
static void *tracked(size_t n) {
    ++attempts;
    if (fail_at && (attempts == fail_at || (persistent && attempts > fail_at))) return NULL;
    size_t *p = calloc(1, 16 + n);
    if (!p) abort();
    *p = n;
    live += n;
    ++blocks;
    if (live > peak) peak = live;
    return (unsigned char *)p + 16;
}
static void put(void *p) {
    if (!p) return;
    size_t *base = (size_t *)((unsigned char *)p - 16);
    assert(blocks && live >= *base);
    live -= *base;
    --blocks;
    free(base);
}
#define MN_ALLOC(n) tracked(n)
#define MN_FREE(p) put(p)
#include "ui.c"

static void empty(void) {
    if (live || blocks) abort();
    fprintf(stderr, "native final 0 blocks and bytes, peak %zu\n", peak);
}
#ifdef MN_TRACK
void mn_track(void) { if (atexit(empty)) abort(); }
int64_t mn_inject(void) {
    const char *site = getenv("MEO_NUKLEAR_FAIL");
    if (!site) return 0;
    long selection = strtol(site,NULL,10);
    persistent = selection < 0;
    if (persistent) selection = -selection;
    if (selection < 1 || selection > 10) abort();
    fail_at = selection == 9 ? 4 : selection == 10 ? 6 :
              selection == 7 ? 3 : selection == 8 ? 5 :
              (size_t)(selection <= 2 ? selection : selection-2);
    return selection;
}
void mn_retry(void) {
    if (live || blocks || !fail_at || attempts != fail_at) abort();
    fail_at = 0;
}
#else
static void start(Ui *u, int w, int h) {
    assert(!mn_input(u) && !mn_layout(u));
    assert(mn_window(u,"Panel",w,h) == 1);
    assert(!mn_row(u,24,0,1));
}
static struct MnFrame finish(Ui *u) {
    assert(!mn_end(u,WINDOW));
    struct MnFrame f = mn_convert(u,OUTPUT);
    assert(f.id > 0 && f.batches > 0 && f.vertices > 0 && f.indices > 0);
    return f;
}
static int cycle(int mode) {
    uint8_t *s = mn_storage(mode);
    if (!s) return 0;
    Ui *u = (Ui *)mn_open(s);
    int success = 0;
    if (u) {
        start(u,320,240);
        assert(!mn_label(u,"Test") && !mn_end(u,WINDOW));
        struct MnFrame f = mn_convert(u,OUTPUT);
        if (f.id < 0) {
            assert(f.id == SPACE && u->phase == IDLE && !u->output);
        } else success = 1;
        mn_drop((uint8_t *)u);
    }
    mn_release(s);
    assert(!live && !blocks);
    return success;
}
static void failures(int mode) {
    peak = attempts = 0;
    assert(cycle(mode));
    size_t count = attempts;
    assert(count == (mode ? 4 : 2));
    printf("%s peak %zu bytes, %zu allocations\n", mode ? "dynamic" : "fixed",peak,count);
    for (size_t i=1; i<=count; ++i) {
        for (persistent=0; persistent<=1; ++persistent) {
            fail_at = i;
            attempts = 0;
            assert(!cycle(mode) && !live && !blocks);
            fail_at = 0;
            assert(cycle(mode));
        }
    }
}
static void spans(void) {
    static _Alignas(16) unsigned char mem[ARENA+OUTPUT+1];
    size_t n = mn_fixed_size();
    memset(mem,0x5a,sizeof mem);
    assert(n == sizeof mem-1 && !mn_fixed(mem+1,n) && !mn_fixed(mem,n-1));
    uint8_t *s = mn_fixed(mem,n);
    Ui *u = (Ui *)mn_open(s);
    assert(u && !mn_open(s));
    start(u,320,240);
    finish(u);
    assert(u->arena == mem && u->output == mem+ARENA);
    mn_drop((uint8_t *)u);
    mn_release(s);
    assert(mem[n] == 0x5a && !live && !blocks);
}

static void controls(Ui *u) {
    int pressed = 0, checked = 0, radio = 0, changed = 0;
    for (int widget=0; widget<6; ++widget) {
        for (int step=0; step<3; ++step) {
            assert(!mn_input(u));
            int x = widget == 4 ? (step==2 ? 150 : 302) : 120;
            assert(!mn_pointer(u,x,54,step==1 || (widget==4 && step==2)));
            assert(!mn_layout(u) && mn_window(u,"Panel",320,240)==1 && !mn_row(u,32,0,1));
            struct MnRect r = mn_bounds(u);
            assert(r.y < 54 && r.y+r.h > 54);
            switch (widget) {
            case 0: pressed += (int)mn_button(u,"Start",1); break;
            case 1: assert(!mn_button(u,"Disabled",0)); break;
            case 2: checked = (int)mn_check(u,"Toggle",checked); break;
            case 3: radio = (int)mn_radio(u,"Mode",radio); break;
            case 4: {
                int64_t v = mn_slider(u,0,10,10,2);
                assert(v>=0 && v<=10 && v%2==0);
                if (v < 10) changed |= 1;
                break;
            }
            case 5: {
                int64_t v = mn_progress(u,0,100);
                assert(v>=0 && v<=100);
                if (v > 0) changed |= 2;
                break;
            }
            }
            finish(u);
        }
    }
    assert(pressed==1 && checked==1 && radio==1 && changed==3);
}
static void editing(Ui *u) {
    unsigned char bytes[8] = {'a'};
    int64_t len = 1;
    for (int step=0; step<6; ++step) {
        assert(!mn_input(u));
        if (step==1) assert(!mn_unicode(u,233));
        if (step==2) assert(!mn_key(u,0,1));
        if (step==3) assert(!mn_key(u,0,0) && !mn_key(u,1,1));
        if (step==4) assert(!mn_key(u,1,0) && !mn_unicode(u,'a'));
        if (step==5) assert(!mn_unicode(u,233));
        assert(!mn_layout(u) && mn_window(u,"Panel",320,240)==1 && !mn_row(u,32,0,1));
        if (step==5) {
            assert(mn_edit(u,bytes,2,len,0)==SPACE && bytes[0]=='a');
            assert(mn_edit(u,"\xff",1,1,0)==RANGE);
            assert(mn_edit(u,"\xc3",1,1,0)==RANGE);
        }
        len = mn_edit(u,bytes,sizeof bytes,len,step==0);
        assert(len >= 0);
        if (step == 1 || step==5) assert(len==3 && !memcmp(bytes,"a\xc3\xa9",3));
        if (step == 3) assert(!len);
        finish(u);
    }
}

static void form_layout(Ui *u) {
    assert(!mn_layout(u) && mn_window(u,"Panel",400,360)==1 && !mn_row(u,40,0,1));
}
static void fields(Ui *u) {
    char a[4] = "abc", b[8] = "B", copy[8] = {0};
    assert(mn_focus(u,1)==STATE && !mn_input(u));
    assert(mn_focus(u,-1)==RANGE && !mn_focus(u,71) && !mn_key(u,0,1));
    form_layout(u);
    assert(mn_field(u,71,a,4,3,SINGLE_LINE,0).active);
    assert(mn_field(u,71,b,8,1,SINGLE_LINE,0).length==STATE);
    assert(!mn_field(u,72,b,8,1,MULTI_LINE,0).active);
    finish(u);
    assert(!mn_input(u) && !mn_key(u,0,0));
    assert(mn_selection(u,copy,2)==SPACE && !copy[0]);
    assert(mn_selection(u,copy,8)==3 && !memcmp(copy,"abc",3));
    assert(!mn_insert(u,"\xf0\x9f\x99\x82"));
    form_layout(u);
    assert(mn_field(u,72,b,8,1,MULTI_LINE,0).length==1 && b[0]=='B');
    assert(mn_field(u,71,a,3,3,SINGLE_LINE,0).length==SPACE && !memcmp(a,"abc",3));
    assert(mn_field(u,71,a,4,3,SINGLE_LINE,0).length==4 && !memcmp(a,"\xf0\x9f\x99\x82",4));
    finish(u);
    assert(!mn_input(u) && !mn_key(u,ESCAPE_FIELD,1));
    form_layout(u);
    struct MnField r=mn_field(u,71,a,4,4,SINGLE_LINE,0);
    assert(r.cancelled && !r.committed && !r.active && r.length==3 && !memcmp(a,"abc",3));
    assert(mn_field(u,73,a,4,3,DISABLED_FIELD,0).length==3);
    assert(mn_field(u,72,b,8,1,MULTI_LINE,0).length==1);
    finish(u);
    assert(!mn_input(u) && !mn_focus(u,71) && !mn_key(u,NEXT_FIELD,1));
    assert(!mn_insert(u,"\n\xc3\xa9") && !mn_key(u,5,1));
    form_layout(u);
    assert(!mn_field(u,71,a,4,3,SINGLE_LINE,0).active);
    r=mn_field(u,72,b,8,1,MULTI_LINE,0);
    assert(r.active && !r.committed && r.length==5 && !memcmp(b,"B\n\xc3\xa9\n",5));
    finish(u);
    assert(!mn_input(u) && !mn_key(u,5,0) && !mn_key(u,COMMIT_FIELD,1));
    form_layout(u);
    r=mn_field(u,72,b,8,5,MULTI_LINE,0);
    assert(!r.active && r.committed && !r.cancelled && r.length==5);
    assert(mn_field(u,71,a,4,3,READ_ONLY,0).length==3);
    finish(u);
    assert(!mn_input(u) && !mn_key(u,PREVIOUS_FIELD,1));
    assert(!mn_key(u,0,1) && !mn_insert(u,"Z"));
    form_layout(u);
    assert(mn_field(u,71,a,4,3,READ_ONLY,0).active && !memcmp(a,"abc",3));
    finish(u);
    assert(!mn_input(u) && mn_selection(u,copy,8)==3 && !mn_key(u,0,0));
    assert(!mn_key(u,2,1));
    form_layout(u);
    assert(mn_field(u,71,a,4,3,READ_ONLY,0).length==3 && !memcmp(a,"abc",3));
    finish(u);
    assert(!mn_input(u) && !mn_key(u,2,0) && !mn_focus(u,81) && !mn_insert(u,"12x"));
    form_layout(u);
    assert(mn_field(u,81,b,8,0,SINGLE_LINE,INTEGER_TEXT).length==RANGE && b[0]=='B');
    assert(mn_field(u,81,b,8,0,SINGLE_LINE,HEX_TEXT).length==RANGE);
    assert(!mn_clear(u) && !mn_input(u) && !mn_focus(u,81) && !mn_insert(u,"-2.25"));
    form_layout(u);
    assert(mn_field(u,81,b,8,0,SINGLE_LINE,DECIMAL_TEXT).length==5 && !memcmp(b,"-2.25",5));
    finish(u);
    assert(!mn_input(u) && !mn_key(u,5,1));
    form_layout(u);
    r=mn_field(u,81,b,8,5,SINGLE_LINE,DECIMAL_TEXT);
    assert(r.committed && !r.active && !r.cancelled);
    finish(u);
    assert(!mn_input(u) && !mn_key(u,5,0));
    form_layout(u);
    assert(mn_field(u,81,b,8,5,SINGLE_LINE,DECIMAL_TEXT).length==5);
    finish(u);
}

static void numbers(Ui *u) {
    int increment=0;
    for (int step=0;step<4;++step) {
        assert(!mn_input(u) && !mn_pointer(u,increment,54,step%2));
        form_layout(u);
        struct MnRect cell=mn_bounds(u);
        increment=(int)(cell.x+cell.w-u->nk.style.property.padding.x-u->nk.style.font->height/2);
        int enabled=step>=2;
        struct MnNumber n=mn_property_int(u,"Count",-10,-5,10,2,enabled);
        assert(!n.status && n.value==(step==3 ? -3 : -5));
        assert(mn_property_float(u,"Rate",-10,-1.25,10,0.25,enabled).value==-1.25);
        assert(mn_slider_int(u,-10,-4,10,2,enabled).value==-4);
        assert(mn_slider_float(u,-1,-0.3,1,0.1,enabled).value==-0.3);
        assert(mn_slider_float(u,-1,0.15,1,0.1,1).status==RANGE);
        assert(mn_slider_int(u,INT64_MIN,0,INT64_MAX,1,1).status==RANGE);
        assert(mn_property_float(u,"Rate",0,0,1,0,1).status==RANGE);
        assert(mn_color(u,-1,1)==RANGE && mn_color(u,4294967296LL,1)==RANGE);
        assert(!mn_row(u,90,0,1) && mn_color(u,0x12345678,enabled)==0x12345678);
        finish(u);
    }
    /* Click the number itself, then reject an oversized decimal paste
       before the upstream signed-int parser can consume it. */
    for (int step=0;step<3;++step) {
        assert(!mn_input(u) && !mn_pointer(u,increment-24,54,step==1));
        if (step==2) assert(!mn_insert(u,"99999999999"));
        form_layout(u);
        struct MnNumber n=mn_property_int(u,"Count",-10,-5,10,2,1);
        if (step==2) {
            assert(n.status==SPACE && !mn_clear(u));
        } else {
            assert(!n.status && n.value==-5);
            finish(u);
        }
    }
    for (int step=0;step<4;++step) {
        assert(!mn_input(u) && !mn_pointer(u,120,120,step%2));
        form_layout(u);
        assert(!mn_row(u,100,0,1));
        int64_t picked=mn_color(u,0xff000080,step>=2);
        assert(picked>=0 && (picked&255)==128 && (picked!=0xff000080)==(step==3));
        finish(u);
    }
    assert(!mn_input(u) && !mn_pointer(u,0,0,0));
    form_layout(u);
    finish(u);
}

static void records(Ui *u) {
    unsigned char widths[] = {68,0,0,0,88,0};
    unsigned char overflow[] = {0,32,0,32,1,0};
    unsigned char maximum[32] = {0};
    int selected = 0;
    double narrow = 0;
    for (int step=0; step<5; ++step) {
        assert(!mn_input(u) && !mn_pointer(u,55,54,step==1 || step==3));
        assert(!mn_layout(u) && mn_window(u,"Panel",step < 4 ? 400 : 600,240)==1);
        assert(mn_columns(u,24,NULL,2)==RANGE && mn_columns(u,24,widths,3)==RANGE);
        assert(mn_columns(u,24,widths,34)==RANGE && mn_columns(u,24,overflow,6)==RANGE);
        assert(!mn_columns(u,32,widths,sizeof widths));
        assert(mn_aligned(u,"bad",3)==RANGE && mn_selectable(u,"bad",-1,0)==RANGE);
        assert(mn_bounds(u).w==68);
        selected=(int)mn_selectable(u,"Row",0,selected);
        assert(selected==(step==1 || step==2));
        if (!step) narrow=mn_bounds(u).w;
        if (step==4) assert(mn_bounds(u).w==narrow+200);
        assert(!mn_aligned(u,"Title",1) && mn_bounds(u).w==88);
        assert(!mn_aligned(u,"12",2) && mn_bounds(u).w==68);
        assert(!mn_columns(u,24,maximum,sizeof maximum));
        assert(!mn_space(u,15) && !mn_label(u,"x"));
        finish(u);
    }
    for (int step=0; step<6; ++step) {
        assert(!mn_input(u) && !mn_pointer(u,100,90,0));
        if (step==1) assert(!mn_scroll(u,-4));
        assert(!mn_layout(u) && mn_window(u,"Panel",400,240)==1);
        if (step==3) {
            assert(!mn_row(u,300,0,1) && !mn_label(u,"before"));
            assert(mn_selectable(u,"clipped",0,1)==1);
        }
        assert(!mn_row(u,132,0,1));
        assert(mn_list(u,"Items",1024,1000000).open==RANGE);
        assert(mn_list(u,"Items",0,1).open==RANGE);
        int count=step==5 ? 1 : 10000;
        struct MnRows rows=mn_list(u,"Items",24,count);
        if (step==3) {
            assert(!rows.open && !u->list.scroll_pointer && mn_end(u,LIST_VIEW)==STATE);
        } else {
            assert(rows.open==1 && rows.first>=0 && rows.end>rows.first && rows.end<=count);
            assert(rows.end-rows.first<8);
            if (step==2 || step==4) assert(rows.first>0);
            if (step==5) assert(rows.first==0 && rows.end==1);
            assert(mn_list(u,"Nested",24,10).open==STATE);
            assert(mn_row(u,25,0,1)==RANGE && !mn_row(u,24,0,1));
            for (int i=(int)rows.first; i<rows.end; ++i) assert(!mn_label(u,"record"));
            assert(!mn_end(u,LIST_VIEW) && !u->list.scroll_pointer && !u->list.ctx);
        }
        finish(u);
    }
    start(u,320,240);
    assert(!mn_row(u,120,0,1) && mn_list(u,"Items",24,200).open==1);
    assert(!mn_row(u,24,0,1) && mn_end(u,WINDOW)==STATE);
    for (int i=0; i<95; ++i) assert(!mn_label(u,"x"));
    assert(mn_selectable(u,"too many",0,0)==SPACE);
    assert(u->phase==IDLE && !u->list_height && !u->list.ctx && !u->depth);
    start(u,320,240);
    finish(u);
}

static void layout(Ui *u) {
    start(u,280,180);
    struct MnRect narrow = mn_bounds(u);
    assert(!mn_space(u,1) && !mn_row(u,22,70,3));
    assert(mn_bounds(u).w==70 && !mn_space(u,2));
    assert(mn_bounds(u).x>140);
    finish(u);
    start(u,560,180);
    assert(mn_bounds(u).w > narrow.w+250);
    assert(mn_begin(u,GROUP,"Nested")==1);
    assert(!mn_row(u,20,0,1) && !mn_label(u,"inside"));
    assert(!mn_end(u,GROUP) && mn_begin(u,TREE,"Tree")==1);
    assert(!mn_row(u,20,0,1) && !mn_label(u,"leaf"));
    assert(!mn_end(u,TREE));
    finish(u);
    for (int i=0; i<4; ++i) {
        assert(!mn_input(u) && !mn_pointer(u,70,80,0));
        if (i==1) assert(!mn_scroll(u,-3));
        assert(!mn_layout(u) && mn_window(u,"Panel",320,160)==1 && !mn_row(u,24,0,1));
        if (i==2) assert(mn_offset(u)>0);
        for (int j=0; j<20; ++j) assert(!mn_label(u,"scroll"));
        assert(!mn_begin(u,GROUP,"clipped"));
        struct MnFrame f=finish(u);
        int clipped=0;
        for (int j=0; j<f.batches; ++j) {
            struct MnBatch b=mn_batch(u,f.id,j);
            if (b.y>=0 && b.h>0 && b.y+b.h<=160) clipped=1;
        }
        assert(clipped);
    }
    assert(!mn_clear(u) && !mn_collapse(u,"Panel",1));
    assert(!mn_input(u) && !mn_layout(u) && !mn_window(u,"Panel",320,160));
    assert(mn_end(u,WINDOW)==STATE && mn_convert(u,OUTPUT).id>0);
    assert(!mn_clear(u) && !mn_collapse(u,"Panel",0));
}
static void fonts(Ui *u) {
    mn_clear(u);
    unsigned char rows[GLYPHS*ROWS]={0};
    int64_t original=mn_font(u);
    struct nk_user_font_glyph fallback, missing;
    const struct nk_user_font *font=u->nk.style.font;
    font->query(font->userdata,16,&fallback,'?',0);
    font->query(font->userdata,16,&missing,0x2603,0);
    assert(missing.uv[0].x==fallback.uv[0].x && missing.uv[1].x==fallback.uv[1].x);
    assert(mn_bake(u,rows,sizeof rows-1,16)==RANGE);
    rows[0]=32;
    assert(mn_bake(u,rows,sizeof rows,16)==INVALID);
    rows[0]=0;
    rows[('?' - 32)*ROWS]=14;
    int64_t pending=mn_bake(u,rows,sizeof rows,16);
    assert(pending>0 && mn_input(u)==STATE && !mn_clear(u));
    assert(mn_commit(u,pending,1)==STALE && mn_font(u)==original);
}

static void interrupted(Ui *u) {
    assert(!mn_input(u));
    assert(mn_unicode(u,0xd800)==RANGE);
    for (int i=0; i<NK_INPUT_MAX-1; i++) assert(!mn_unicode(u,'A'));
    assert(mn_unicode(u,'A')==SPACE && !mn_clear(u));
    start(u,320,240);
    assert(mn_begin(u,DIALOG,"Alert")==1 && !mn_row(u,20,0,1));
    struct nk_color normal=u->nk.style.text.color;
    assert(!mn_style(u,0xff0000,24) && !mn_style(u,0x00ff00,32));
    assert(u->nk.style.text.color.g==255 && !u->nk.style.text.color.r);
    assert(mn_measure(u,"AB")==48 && mn_end(u,DIALOG)==STATE);
    assert(!mn_clear(u) && !mn_clear(u) && mn_measure(u,"AB")==24);
    assert(!u->nk.stacks.fonts.head && !u->nk.stacks.colors.head);
    assert(!memcmp(&normal,&u->nk.style.text.color,sizeof normal));
    start(u,320,240);
    assert(mn_begin(u,DIALOG,"Alert")==1 && !mn_dismiss(u) && !mn_end(u,DIALOG));
    finish(u);
    start(u,320,240);
    assert(!mn_end(u,WINDOW) && mn_convert(u,1).id==SPACE && !u->output);
    start(u,320,240);
    char buf[257];
    memset(buf,'a',sizeof buf);
    buf[256]=0;
    assert(mn_label(u,buf)==RANGE);
    buf[255]=0;
    for (int i=0;i<16;i++) assert(!mn_label(u,buf));
    assert(mn_label(u,buf)==SPACE && u->phase==IDLE);
    start(u,320,240);
    struct MnFrame f=finish(u);
    assert(mn_batch(u,f.id,f.batches).image==RANGE);
    assert(mn_copy(u,f.id,1,buf,sizeof(char))==SPACE && buf[0]=='a');
    ((nk_draw_index *)u->indices.memory.ptr)[0]=(nk_draw_index)f.vertices;
    assert(!validate(u));
    assert(!mn_input(u) && mn_batch(u,f.id,0).image==STALE);
    assert(!mn_clear(u) && mn_copy(u,f.id,1,buf,sizeof buf)==STALE);
}

static void popups(Ui *u) {
    for (int kind=COMBO; kind<=MENU; ++kind) {
        int opened=0;
        for (int step=0; step<3; ++step) {
            assert(!mn_input(u) && !mn_pointer(u,90,54,step==1));
            assert(!mn_layout(u) && mn_window(u,"Panel",320,240)==1 && !mn_row(u,32,0,1));
            int64_t open = mn_begin(u,kind,"Choice");
            assert(open>=0);
            if (open) {
                assert(!mn_row(u,24,0,1) && !mn_label(u,"Option"));
                assert(!mn_dismiss(u) && !mn_end(u,kind));
                ++opened;
            }
            finish(u);
        }
        assert(opened==1);
    }
}

static struct MnFrame reference(Ui *u) {
    unsigned char samples[] = {0,40,255,10};
    assert(!mn_clear(u));
    int64_t logo = mn_register(u);
    start(u,320,240);
    assert(mn_plot(u,samples,4,5)==RANGE);
    assert(!mn_plot(u,samples,4,4) && !mn_image(u,logo) && !mn_tooltip(u,"help"));
    struct MnFrame f = finish(u);
    int found = 0;
    for (int i=0;i<f.batches;++i) {
        struct MnBatch b=mn_batch(u,f.id,i);
        if (b.image==logo) found++;
        else assert(b.image==mn_font(u));
    }
    assert(f.batches==6 && f.vertices==140 && f.indices==210);
    assert(found==1 && !mn_clear(u) && !mn_unregister(u,logo));
    assert(mn_image(u,logo)==STALE);
    return f;
}

static void interaction(Ui *u) {
    assert(!mn_clear(u) && !mn_input(u) && !mn_cancel(u));
    assert(mn_mouse(u,0,0,NK_BUTTON_MAX+1,1)==RANGE);
    assert(mn_key(u,KEY_COUNT,1)==RANGE && mn_keys(u,0).down==STATE);
    assert(!mn_layout(u) && mn_pointer_state(u,0).down==RANGE);
    assert(mn_region(u,0,0,0,0,0).w==STATE && mn_disabled(u)==STATE);
    assert(mn_panel(u,"One",0,0,320,300)==1 && !mn_end(u,WINDOW));
    assert(mn_panel(u,"Two",360,0,320,300)==1);
    finish(u);
    assert(!mn_clear(u) && !mn_window_action(u,"Two",8,0,0,0,0));
    assert(mn_window_action(u,"One",1,0,0,0,0)==1);
    assert(!mn_input(u) && !mn_mouse(u,60,55,1,1) && !mn_layout(u));
    assert(mn_panel(u,"Two",360,0,320,300)==0);
    assert(mn_panel(u,"One",0,0,320,300)==1 && !mn_row(u,50,0,1));
    assert(mn_hit(u,1,1,0,0,0,0).held);
    assert(!mn_disabled(u) && !mn_disabled(u));
    assert(!mn_end(u,DISABLED) && !mn_hit(u,1,1,0,0,0,0).hovered);
    assert(!mn_focus_button(u,51,"Disabled",1) && !mn_check(u,"Off",0));
    assert(!mn_end(u,DISABLED) && !u->disabled && !u->nk.current->widgets_disabled);
    assert(mn_pointer_state(u,1).down && !mn_focus_id(u));
    finish(u);
    assert(!mn_clear(u) && !mn_window_action(u,"Two",7,0,0,0,0));
    assert(!mn_input(u) && !mn_mouse(u,260,155,0,0) && !mn_layout(u));
    struct MnHit drag = mn_hit(u,1,0,10,40,120,40);
    assert(drag.previous && !drag.hovered && drag.held && !drag.pressed);
    assert(mn_panel(u,"Two",360,0,320,300)==1 && !mn_end(u,WINDOW));
    assert(mn_panel(u,"One",0,0,320,300)==1);
    for (int i=0;i<192;++i) assert(mn_offsets(u,"G",0,0,0).x==0);
    assert(mn_offsets(u,"G",0,0,0).x==SPACE && u->phase==IDLE);
    assert(!mn_input(u) && !mn_cancel(u) && !mn_layout(u));
    assert(mn_pointer_state(u,1).cancelled && !mn_pointer_state(u,1).released);
    assert(!mn_clear(u));
    puts("PASS hidden focus, drag, nested disabling, cancellation and scroll budget");
}
static void desktop(Ui *u) {
    assert(!mn_clear(u));
    int64_t image = mn_register(u);
    assert(image > 0);
    unsigned char widths[] = {1,0,3,0}, mins[] = {144,0,160,0};
    assert(!mn_input(u) && !mn_key(u,10,1) && !mn_layout(u));
    assert(mn_panel(u,"Left",0,0,500,640)==1);
    assert(mn_bar(u)==1 && !mn_row(u,24,90,2));
    assert(mn_begin(u,MENU,"File")==0 && !mn_label(u,"View"));
    assert(!mn_end(u,MENU_BAR) && mn_bar(u)==STATE);
    assert(mn_navigate(u,2,3)==0);
    assert(!mn_widths(u,28,widths,4,1));
    double w = mn_bounds(u).w;
    memset(widths,0,sizeof widths);
    assert(w>50 && !mn_label(u,"Small") && mn_bounds(u).w > w*2.8);
    assert(!mn_label(u,"Large"));
    assert(!mn_widths(u,28,mins,4,2) && mn_bounds(u).w>=144);
    assert(!mn_button_style(u,0xaa3300ff,0xffffffff,3));
    assert(!mn_icon_button(u,11,0,"Plus",0));
    assert(!mn_icon_button(u,0,image,"Image",0) && !mn_end(u,BUTTON_STYLE));
    assert(!mn_free_layout(u,80,2));
    assert(mn_label(u,"No cell")==STATE && mn_place(u,1,1,100,90)==RANGE);
    assert(!mn_place(u,5,6,92,30) && mn_place(u,6,8,100,20)==STATE);
    assert(!mn_label(u,"First") && !mn_place(u,120,20,128,32) && !mn_label(u,"Next"));
    assert(mn_place(u,1,2,3,4)==STATE && !mn_end(u,FREE_LAYOUT));
    uint8_t data[] = {1,2,3,4,5,6,7,8};
    assert(!mn_row(u,70,0,1));
    assert(mn_series(u,data,8,3,4,0)==RANGE && !mn_series(u,data,8,2,4,0));
    assert(!mn_series(u,data,8,4,2,1));
    assert(mn_canvas(u)==1 && mn_row(u,24,0,1)==STATE);
    assert(mn_draw(u,0,0,0,30,10,0,255,"",0)==RANGE);
    assert(mn_draw(u,1,0,0,-1,10,0,255,"",0)==RANGE);
    assert(mn_draw(u,4,0,0,15,15,0,255,"",image+1)==STALE);
    assert(mn_path(u,data,5,1,255,0)==RANGE);
    for (int i=0;i<128;++i)
        assert(!mn_draw(u,0,1,1,500,500,1,0xff00ffff,"",0));
    assert(mn_draw(u,0,1,1,5,5,1,255,"",0)==SPACE);
    assert(!mn_end(u,CANVAS) && !mn_end(u,WINDOW));
    assert(mn_panel(u,"Left",0,0,140,150)==STATE);
    assert(mn_panel(u,"Right",510,0,240,300)==1);
    assert(mn_window_rect(u).x==510 && !mn_scroll_to(u,0,27) && mn_offset(u)==27);
    assert(!mn_widths(u,28,mins,4,2) && mn_bounds(u).w==144);
    assert(!mn_end(u,WINDOW) && mn_convert(u,OUTPUT).id>0 && !mn_clear(u));
    assert(!mn_window_action(u,"Left",3,0,0,0,0) && mn_window_action(u,"Left",1,0,0,0,0));
    assert(!mn_window_action(u,"Left",5,8,10,420,340));
    assert(!mn_window_action(u,"Right",4,0,0,0,0) && mn_window_action(u,"Right",0,0,0,0,0));
    assert(!mn_input(u) && !mn_key(u,10,0) && !mn_layout(u));
    assert(mn_panel(u,"Left",0,0,500,640)==1 && mn_window_rect(u).w==420);
    assert(!mn_row(u,24,0,1) && mn_tree(u,"Same",1,0)==0 && mn_tree(u,"Same",2,1)==1);
    assert(!mn_end(u,TREE) && !mn_end(u,WINDOW));
    assert(!mn_panel(u,"Right",510,0,240,300));
    assert(mn_convert(u,OUTPUT).id>0 && !mn_clear(u));
    assert(!mn_unregister(u,image));
    start(u,420,300);
    assert(mn_popup_at(u,"Options",15,15,220,120,0,0)==1);
    assert(!mn_row(u,24,0,1) && !mn_button_style(u,0xff,255,3));
    assert(!mn_button_style(u,0xff,255,7) && u->nk.style.button.rounding==7);
    assert(!mn_clear(u) && !u->nk.stacks.style_items.head && !u->nk.stacks.floats.head);
    assert(!mn_input(u) && !mn_key(u,ESCAPE_FIELD,1) && !mn_layout(u));
    assert(mn_window(u,"Panel",420,300)==1 && !mn_row(u,24,0,1));
    assert(mn_popup_at(u,"Options",15,15,220,120,0,0)==1);
    assert(!mn_row(u,24,0,1) && !mn_item(u,"Back",1) && !mn_end(u,DIALOG));
    finish(u);
    int opened = 0;
    for (int i=0;i<3;++i) {
        assert(!mn_input(u) && !mn_mouse(u,100,60,3,i==1) && !mn_layout(u));
        assert(mn_window(u,"Panel",420,300)==1 && !mn_row(u,24,0,1));
        int menu = mn_popup_at(u,"",20,30,200,100,160,110);
        assert(menu>=0);
        if (menu) {
            ++opened;
            assert(!mn_row(u,24,0,1) && !mn_item(u,"Action",1));
            assert(!mn_dismiss(u) && !mn_end(u,CONTEXT_MENU));
        }
        finish(u);
    }
    assert(opened && !mn_clear(u));
}

static void appearance(Ui *u) {
    assert(!mn_clear(u));
    int64_t sheet = mn_texture(u,64,32);
    int64_t tile = mn_subimage(u,sheet,16,8,24,16);
    assert(tile>0 && mn_subimage(u,tile,0,0,1,1)==RANGE);
    assert(mn_cursor(u,NK_CURSOR_ARROW,tile,24,0)==RANGE);
    assert(!mn_cursor(u,NK_CURSOR_ARROW,tile,2,3));
    assert(mn_remove_view(u,sheet)==RANGE);
    start(u,320,240);
    assert(!mn_cursor_select(u,NK_CURSOR_ARROW));
    assert(mn_skin(u,2,tile,12,2,12,2)==RANGE);
    for (int i=0;i<5;++i) assert(!mn_skin(u,2,tile,2,2,2,2));
    assert(mn_skin(u,1,tile,0,0,0,0)==SPACE);
    assert(!mn_button_style(u,255,255,0));
    assert(mn_button_style(u,255,255,0)==SPACE);
    assert(!mn_clear(u));
    assert(!u->nk.stacks.style_items.head && u->nk.style.button.normal.type==NK_STYLE_ITEM_COLOR);

    int link=0, repeat=0, opened=0;
    for (int task=0;task<5;++task) {
        for (int i=0;i<4;++i) {
            int down = i==1 || i==2;
            assert(!mn_input(u) && !mn_pointer(u,30,54,down));
            if (task==2) assert(!mn_wheel(u,0,1));
            if (task==4 && i==1) assert(!mn_key(u,5,1));
            if (task==4 && i==2) assert(!mn_key(u,5,0));
            assert(!mn_layout(u) && mn_window(u,"Panel",320,240)==1);
            assert(!mn_row(u,task==2 ? 80 : 32,80,1));
            if (task==0) {
                link+=mn_link(u,"Example",0,1,255,255,255);
            } else if (task==1) {
                repeat+=mn_repeat(u,"Hold",1);
                assert(u->nk.button_behavior==NK_BUTTON_DEFAULT);
            } else if (task==2) {
                assert(mn_knob(u,0,2,8,2,NK_UP,360,1).status==RANGE);
                struct MnNumber k=mn_knob(u,0,2,8,2,NK_UP,60,!down);
                assert(!k.status && k.value==(down ? 2 : 4));
            } else if (task==3) {
                assert(mn_chart_slot(u,0,2,1,255,255)==1);
                assert(mn_disabled(u)==STATE && mn_style(u,255,12)==STATE);
                for (int j=1;j<4;++j) assert(mn_chart_slot(u,1,2,0,255,255)==j);
                assert(mn_chart_slot(u,1,2,0,255,255)==SPACE);
                int event=mn_chart_point(u,0,255);
                assert(event==(NK_CHART_HOVERING | (i==3 ? NK_CHART_CLICKED : 0)));
                assert(mn_chart_point(u,4,0)==RANGE);
                assert(!mn_end(u,CHART));
            } else {
                int open=mn_trigger(u,COMBO,"Pick",NK_SYMBOL_PLUS,0,-1,0,144,96);
                assert(open>=0);
                if (open) {
                    ++opened;
                    assert(!mn_row(u,24,0,1));
                    assert(mn_choice(u,"Tile",0,tile,0,1,1)==1);
                    assert(!mn_end(u,COMBO));
                }
            }
            finish(u);
        }
    }
    assert(link==1 && repeat==2 && opened==1);
    start(u,320,240);
    assert(!mn_tip(u,"Help",0,NK_BOTTOM_RIGHT,2,3));
    finish(u);
    assert(!mn_clear(u) && !mn_unregister(u,sheet));
    assert(!u->nk.style.cursor_active && !u->nk.style.cursor_last && !u->nk.style.cursors[NK_CURSOR_ARROW]);
    assert(mn_cursor(u,NK_CURSOR_ARROW,tile,0,0)==STALE);
    puts("PASS link, repeat, knobs, chart events, image choice, tooltip, skin reset and cursor expiry");
}

static void strokes(Ui *u) {
    assert(!mn_clear(u));
    uint8_t desc[] = {2,0,0,255,255,0,255,255,0,255,0};
    size_t baseline = live;
    int64_t old = mn_font(u);
    assert(mn_strokes(u,desc,10,65,3,65,16)==INVALID);
    assert(mn_strokes(u,desc,11,65,3,66,16)==INVALID);
    assert(mn_strokes(u,desc,11,0xd7ff,3,0xd7ff,16)==RANGE);
    for (persistent=0;persistent<=1;++persistent) {
        fail_at = attempts+1;
        assert(mn_strokes(u,desc,11,65,3,65,16)==SPACE && live==baseline && mn_font(u)==old);
        fail_at = 0;
        int64_t trial = mn_strokes(u,desc,11,65,3,65,16);
        assert(trial>0 && mn_atlas_size(u,trial,0)==256 && mn_atlas_size(u,trial,1)==16);
        assert(mn_atlas(u,trial,desc,sizeof desc)==SPACE && !mn_commit(u,trial,0));
        assert(live==baseline && mn_font(u)==old);
    }
    persistent = 0;
    int64_t id = mn_strokes(u,desc,11,65,3,65,32);
    assert(id>0 && !mn_commit(u,id,1) && mn_has(u,65) && !mn_has(u,66) && mn_has(u,67));
    assert(mn_measure(u,"AB")==48);
    const struct nk_user_font *f = u->nk.style.font;
    struct nk_user_font_glyph a,b;
    f->query(f->userdata,32,&a,65,0);
    f->query(f->userdata,32,&b,66,0);
    assert(a.uv[0].x==b.uv[0].x && a.uv[1].y==b.uv[1].y);
    start(u,320,240);
    assert(!mn_label(u,"ABC"));
    finish(u);
    assert(!mn_clear(u));
    int64_t next = mn_strokes(u,desc,11,65,3,65,16);
    assert(next>0 && !mn_commit(u,next,1) && live==baseline+16384);
    assert(mn_strokes(u,desc,11,65,3,65,16)>0);
    /* Drop with both slots live. */
}

int main(void) {
    setbuf(stdout,NULL);
    printf("context %zu draw %zu owner %zu storage %zu\n",
           sizeof(struct nk_context),sizeof(struct nk_draw_command),sizeof(Ui),sizeof(Storage));
    spans();
    struct MnFrame base={0};
    for (int mode=0;mode<2;++mode) {
        failures(mode);
        uint8_t *s=mn_storage(mode);
        Ui *u=(Ui *)mn_open(s);
        controls(u);
        editing(u);
        fields(u);
        numbers(u);
        puts("PASS field identity, selection, UTF-8 rollback, filters, properties, sliders and RGBA");
        records(u);
        puts("PASS mixed columns, selection, clipped and scrolled lists, shrinking data and recovery");
        layout(u);
        popups(u);
        fonts(u);
        interrupted(u);
        struct MnFrame ref=reference(u);
        if (!mode) base=ref;
        else assert(base.batches==ref.batches && base.vertices==ref.vertices && base.indices==ref.indices);
        printf("chart/image/tooltip %lld %lld %lld\n",(long long)ref.batches,
               (long long)ref.vertices,(long long)ref.indices);
        desktop(u);
        interaction(u);
        appearance(u);
        strokes(u);
        puts("PASS desktop scopes, navigation, drawing limits and scalable font rollback");
        mn_drop((uint8_t *)u);
        mn_release(s);
        empty();
    }
    puts("PASS native");
    return 0;
}
#endif
