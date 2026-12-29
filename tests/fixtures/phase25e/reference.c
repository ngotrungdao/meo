/* Identical adapter versions, 320 x 240 software scene and clock probes. */
#include "bridge.h"
#include "ui.h"
#include "metrics.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>

static void frame(uint8_t *w, uint8_t *u, int64_t *atlas, int down) {
    struct MsdlDisplay d=msdl_display(w);
    assert(d.window_width==320 && d.window_height==240 && !d.minimized);
    assert(!mn_input(u));
    if (down) assert(!mn_mouse(u,90,54,1,1));
    assert(!mn_layout(u));
    int64_t font=mn_font(u);
    if (!*atlas) {
        void *rgba=calloc(1,13580);
        assert(rgba && mn_atlas(u,font,rgba,13580)==13580);
        *atlas=msdl_texture(w,1,485,7,rgba,13580,1940);
        free(rgba);
        assert(*atlas>0);
    }
    assert(mn_window(u,"Tracked",320,240)==1);
    assert(!mn_row(u,32,0,1) && mn_button(u,"Count",1)==down && !mn_end(u,1));
    struct MnFrame f=mn_convert(u,1703936);
    assert(f.id>0 && !msdl_clear(w,1184274));
    int64_t vb=20*f.vertices, ib=4*f.indices;
    void *v=calloc(1,(size_t)vb), *i=calloc(1,(size_t)ib);
    assert(v && i && mn_copy(u,f.id,0,v,vb)==vb && mn_copy(u,f.id,1,i,ib)==ib);
    int64_t next=0;
    for (int64_t j=0;j<f.batches;++j) {
        struct MnBatch b=mn_batch(u,f.id,j);
        assert(b.image==font && b.first==next);
        assert(!msdl_triangles(w,*atlas,v,vb,i,ib,next,b.count,b.x,b.y,b.w,b.h,
                               d.pixel_width/320.0,d.pixel_height/240.0));
        next+=b.count;
    }
    assert(next==f.indices);
    free(i);
    free(v);
    assert(!msdl_present(w) && !mn_clear(u));
}

int main(void) {
    uint8_t *w=msdl_open("Tracked",320,240,0);
    uint8_t *mem=mn_storage(0), *u=mn_open(mem);
    int64_t atlas=0, samples[35];
    assert(w && u);
    puts("ready");
    fflush(stdout);
    int64_t start=lake_wall_ns();
    frame(w,u,&atlas,0);
    int64_t first=lake_wall_ns()-start;
    for (int k=0;k<35;++k) {
        start=lake_wall_ns();
        frame(w,u,&atlas,0);
        samples[k]=lake_wall_ns()-start;
    }
    start=lake_wall_ns();
    frame(w,u,&atlas,1);
    int64_t latency=lake_wall_ns()-start;
    char text[4096];
    start=lake_wall_ns();
    int64_t cpu=lake_cpu_ns();
    int polls=0;
    while (lake_wall_ns()-start<1000000000) {
        struct MsdlEvent e=msdl_next(w,50,text,sizeof text);
        assert(e.kind>=0 && e.kind!=2 && e.kind!=3 && polls++<=256);
    }
    int64_t used=lake_cpu_ns()-cpu, elapsed=lake_wall_ns()-start;
    mn_drop(u);
    mn_release(mem);
    msdl_drop(w);
    printf("%lld\n%lld\n%lld\n%lld\n",(long long)first,(long long)latency,
           (long long)elapsed,(long long)used);
    for (int k=5;k<35;++k) printf("%lld\n",(long long)samples[k]);
    printf("%lld\n",(long long)lake_peak_bytes());
    return 0;
}
