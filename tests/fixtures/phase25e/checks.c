/* Reuse the SDL owner and provider ledgers with local draw fault injection. */
#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int deny, presents;
static bool geometry(SDL_Renderer *r, SDL_Texture *t, const SDL_Vertex *vertices,
                     int count, const int *indices, int size) {
    if (deny == 1) return SDL_SetError("denied geometry");
    return SDL_RenderGeometry(r,t,vertices,count,indices,size);
}
static bool present(SDL_Renderer *r) {
    if (deny == 2) return SDL_SetError("denied presentation");
    if (!presents && getenv("MEO_GUI_REFERENCE")) {
        SDL_Surface *s = SDL_RenderReadPixels(r,NULL);
        if (!s || s->w!=320 || s->h!=240) abort();
        SDL_Surface *rgb = SDL_ConvertSurface(s,SDL_PIXELFORMAT_RGB24);
        if (!rgb || !SDL_SavePNG(rgb,"panel.png")) abort();
        SDL_DestroySurface(rgb);
        SDL_DestroySurface(s);
    }
    ++presents;
    return SDL_RenderPresent(r);
}
#define SDL_RenderGeometry geometry
#define SDL_RenderPresent present
#include "../phase25c/lifetime.c"

void gui_fault(int64_t code) {
    stage = code == 3 ? 10 : 0;
    deny = (int)code;
}
void gui_live(int64_t expected) {
    require(windows==1 && renderers==1 && textures==expected && records==1+expected);
}
void gui_empty(void) { balanced(); }
int64_t gui_presented(void) { return presents; }

#ifndef GUI_TRACK
int main(void) {
    track();
    uint8_t *owner = msdl_open("Pixels",64,64,1);
    require(owner);
    MsdlWindow *w = (MsdlWindow *)owner;
    SDL_Renderer *r = w->renderer;
    unsigned char rgba[] = {255,0,0,255};
    int64_t id = msdl_texture(owner,1,1,1,rgba,4,4);
    require(id>0);
    MsdlVertex v[4] = {
        {1,1,0,0,{255,255,255,255}}, {9,1,1,0,{255,255,255,255}},
        {9,9,1,1,{255,255,255,255}}, {1,9,0,1,{255,255,255,255}}
    };
    Uint32 ix[] = {0,1,2,0,2,3};
    SDL_Rect before={1,2,8,9}, after;
    require(msdl_clear(owner,0)==0 && SDL_SetRenderScale(r,1.5f,1.5f));
    require(SDL_SetRenderClipRect(r,&before));
    SDL_ScaleMode sampling;
    require(SDL_SetTextureScaleMode(w->textures->image,SDL_SCALEMODE_LINEAR));
    require(SDL_SetTextureColorModFloat(w->textures->image,0.5f,0.25f,0.75f));
    require(SDL_SetTextureAlphaModFloat(w->textures->image,0.5f));
    for (int mode=0; mode<2; mode++) {
        deny=1-mode;
        require(msdl_triangles(owner,id,v,sizeof v,ix,sizeof ix,0,6,2,3,5,4,2,2)==-deny);
        float x,y;
        require(SDL_GetRenderScale(r,&x,&y) && x==1.5f && y==1.5f);
        require(SDL_GetRenderClipRect(r,&after) && SDL_RectsEqual(&before,&after));
        require(SDL_GetTextureScaleMode(w->textures->image,&sampling) && sampling==SDL_SCALEMODE_LINEAR);
        float red,green,blue,alpha;
        require(SDL_GetTextureColorModFloat(w->textures->image,&red,&green,&blue));
        require(SDL_GetTextureAlphaModFloat(w->textures->image,&alpha));
        require(red==0.5f && green==0.25f && blue==0.75f && alpha==0.5f);
    }
    require(SDL_SetRenderScale(r,1,1) && SDL_SetRenderClipRect(r,NULL));
    require(msdl_triangles(owner,id,v,sizeof v,ix,sizeof ix,INT64_MAX,6,0,0,9,9,1,1)<0);
    require(msdl_triangles(owner,id,v,sizeof v,ix,sizeof ix-1,0,6,0,0,9,9,1,1)<0);
    ix[5]=4;
    require(msdl_triangles(owner,id,v,sizeof v,ix,sizeof ix,0,6,0,0,9,9,1,1)<0);
    /* Compare all 400 pixels with a 2x scaled reference mask. */
    for (int y=0;y<20;++y) for (int x=0;x<20;++x) {
        int expected = x>=4 && x<14 && y>=6 && y<14 ? 0xff0000 : 0;
        require(msdl_pixel(owner,x,y)==expected);
    }
    require(!msdl_recreate(owner));
    require(msdl_triangles(owner,id,v,sizeof v,ix,sizeof ix,0,3,0,0,9,9,1,1)<0);
    msdl_drop(owner);
    balanced();
    puts("pixels OK");
    return 0;
}
#endif
