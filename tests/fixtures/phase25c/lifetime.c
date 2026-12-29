/* Real SDL, with one deterministic failure per acquisition stage.
   Keep all interposition local to this test translation unit. */
#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <stddef.h>

static int stage, windows, renderers, records, sessions, keyboards;
static SDL_Texture *images[16];
static int textures, creates, updates, draws, destroys;
#define require(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d failed: %s\n", __FILE__, __LINE__, #condition); abort(); \
} } while (0)

/* Some release builds disable SDL_GetNumAllocations. Install a counting
   allocator before the first SDL call in these dedicated test processes. */
typedef union { max_align_t alignment; size_t bytes; } Size;
static atomic_size_t blocks, bytes;

static void *SDLCALL allocate(size_t n) {
    if (n > SIZE_MAX - sizeof(Size)) return NULL;
    Size *p = malloc(sizeof(Size) + n);
    if (!p) return NULL;
    p->bytes = n;
    ++blocks;
    bytes += n;
    return p + 1;
}
static void SDLCALL discard(void *data) {
    if (!data) return;
    Size *p = (Size *)data - 1;
    bytes -= p->bytes;
    --blocks;
    free(p);
}
static void *SDLCALL zeroed(size_t n, size_t width) {
    if (n && width > SIZE_MAX / n) return NULL;
    void *p = allocate(n * width);
    if (p) memset(p, 0, n * width);
    return p;
}
static void *SDLCALL resize_block(void *data, size_t n) {
    if (!data) return allocate(n);
    if (!n) { discard(data); return NULL; }
    if (n > SIZE_MAX - sizeof(Size)) return NULL;
    Size *p = (Size *)data - 1;
    size_t old = p->bytes;
    Size *next = realloc(p, sizeof(Size) + n);
    if (!next) return NULL;
    bytes -= old;
    bytes += n;
    next->bytes = n;
    return next + 1;
}

static void track(void) {
    require(SDL_SetMemoryFunctions(allocate, zeroed, resize_block, discard));
}
static int runtime_version(void) {
    return stage == 5 ? SDL_VERSION - 1 : SDL_GetVersion();
}

static void *owner(size_t n, size_t size) {
    if (stage == 1) return NULL;
    void *p = calloc(n, size);
    if (p) ++records;
    return p;
}
static void release(void *p) {
    require(p && records > 0);
    --records;
    free(p);
}
static bool init(SDL_InitFlags flags) {
    if (stage == 2) return SDL_SetError("denied startup");
    bool ok = SDL_InitSubSystem(flags);
    if (ok) ++sessions;
    return ok;
}
static void quit(SDL_InitFlags flags) {
    require(sessions > 0 && windows < sessions);
    --sessions;
    SDL_QuitSubSystem(flags);
}
static SDL_Window *window(const char *name, int w, int h, SDL_WindowFlags flags) {
    if (stage == 3) { SDL_SetError("denied window"); return NULL; }
    SDL_Window *p = SDL_CreateWindow(name, w, h, flags);
    if (p) ++windows;
    return p;
}
static SDL_Renderer *renderer(SDL_Window *w, const char *name) {
    if (stage == 4) { SDL_SetError("denied renderer"); return NULL; }
    SDL_Renderer *p = SDL_CreateRenderer(w, name);
    if (p) ++renderers;
    return p;
}
static SDL_Texture *image(SDL_Renderer *r, SDL_PixelFormat format, SDL_TextureAccess access, int w, int h) {
    ++creates;
    if (stage == 9) { SDL_SetError("denied texture"); return NULL; }
    SDL_Texture *p = SDL_CreateTexture(r, format, access, w, h);
    if (p) {
        require(textures < 16);
        images[textures++] = p;
    }
    return p;
}
static bool upload(SDL_Texture *p, const SDL_Rect *rect, const void *pixels, int pitch) {
    ++updates;
    if (stage == 10) return SDL_SetError("denied upload");
    return SDL_UpdateTexture(p, rect, pixels, pitch);
}
static bool draw(SDL_Renderer *r, SDL_Texture *p, const SDL_FRect *src, const SDL_FRect *dst) {
    ++draws;
    require(SDL_GetRendererFromTexture(p) == r);
    return SDL_RenderTexture(r, p, src, dst);
}
static void drop_image(SDL_Texture *p) {
    int i = 0;
    while (i < textures && images[i] != p) ++i;
    require(i < textures);
    images[i] = images[--textures];
    images[textures] = NULL;
    ++destroys;
    SDL_DestroyTexture(p);
}
static void drop_renderer(SDL_Renderer *p) {
    require(renderers > 0);
    for (int i = 0; i < textures; ++i) require(SDL_GetRendererFromTexture(images[i]) != p);
    --renderers;
    SDL_DestroyRenderer(p);
}
static void drop_window(SDL_Window *p) {
    require(windows > renderers && SDL_GetRenderer(p) == NULL);
    --windows;
    SDL_DestroyWindow(p);
}
static bool start_input(SDL_Window *p) {
    if (!SDL_StartTextInput(p)) return false;
    ++keyboards;
    return true;
}
static bool stop_input(SDL_Window *p) {
    if (!SDL_StopTextInput(p)) return false;
    require(keyboards > 0);
    --keyboards;
    return true;
}

#define SDL_StartTextInput start_input
#define SDL_StopTextInput stop_input
#define SDL_SetWindowFullscreen(w, on) (stage == 6 ? SDL_SetError("denied fullscreen") : SDL_SetWindowFullscreen(w, on))
#define SDL_MinimizeWindow(w) (stage == 7 ? SDL_SetError("denied minimize") : SDL_MinimizeWindow(w))
#define SDL_RestoreWindow(w) (stage == 8 ? SDL_SetError("denied restore") : SDL_RestoreWindow(w))
#define calloc owner
#define free release
#define SDL_GetVersion runtime_version
#define SDL_InitSubSystem init
#define SDL_QuitSubSystem quit
#define SDL_CreateWindow window
#define SDL_CreateRenderer renderer
#define SDL_CreateTexture image
#define SDL_UpdateTexture upload
#define SDL_RenderTexture draw
#define SDL_DestroyTexture drop_image
#define SDL_DestroyRenderer drop_renderer
#define SDL_DestroyWindow drop_window
#include "bridge.c"
#undef calloc
#undef free

static void balanced(void) {
    require(!clients && !sessions && !windows && !renderers && !textures && !records && !keyboards && !SDL_WasInit(0));
    if (blocks || bytes) {
        fprintf(stderr, "SDL live %zu blocks, %zu bytes\n", (size_t)blocks, (size_t)bytes);
        _Exit(2);
    }
}

/* A fixed trace enters the real SDL queue. String literals remain live
   throughout dispatch. The caller must copy before reusing its scratch. */
void msdl_trace(int64_t first, int64_t second) {
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Event events[] = {
        {.window = {.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, .windowID = (SDL_WindowID)first}},
        {.key = {.type = SDL_EVENT_KEY_DOWN, .windowID = (SDL_WindowID)second,
                 .scancode = SDL_SCANCODE_A, .key = SDLK_A, .mod = SDL_KMOD_LSHIFT, .repeat = true}},
        {.edit = {.type = SDL_EVENT_TEXT_EDITING, .windowID = (SDL_WindowID)second,
                  .text = "Méo", .start = 1, .length = 1}},
        {.text = {.type = SDL_EVENT_TEXT_INPUT, .windowID = (SDL_WindowID)second, .text = "世界"}},
        {.key = {.type = SDL_EVENT_KEY_UP, .windowID = (SDL_WindowID)second, .key = SDLK_A}},
        {.motion = {.type = SDL_EVENT_MOUSE_MOTION, .windowID = (SDL_WindowID)second,
                    .which = SDL_TOUCH_MOUSEID, .x = 12.5f, .yrel = -1}},
        {.button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN, .windowID = (SDL_WindowID)second,
                    .button = SDL_BUTTON_LEFT, .clicks = 2}},
        {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .windowID = (SDL_WindowID)second,
                   .y = 2.5f, .direction = SDL_MOUSEWHEEL_FLIPPED}},
        {.tfinger = {.type = SDL_EVENT_FINGER_CANCELED, .windowID = (SDL_WindowID)second,
                     .touchID = 17, .fingerID = UINT64_MAX - 5, .x = 0.5f}},
        {.window = {.type = SDL_EVENT_WINDOW_FOCUS_LOST, .windowID = (SDL_WindowID)second}},
        {.type = SDL_EVENT_USER},
        {.text = {.type = SDL_EVENT_TEXT_INPUT, .windowID = (SDL_WindowID)second, .text = "too long"}},
        {.type = SDL_EVENT_QUIT}
    };
    for (size_t i = 0; i < sizeof events / sizeof *events; ++i) {
        events[i].common.timestamp = 100 + i;
        require(SDL_PushEvent(&events[i]));
    }
}

#ifdef MSDL_TRACK_PROJECT
static void finish(void) {
    balanced();
    fprintf(stderr, "native final 0\n");
}
void msdl_track(void) { track(); require(atexit(finish) == 0); }
void msdl_no_textures(void) {
    require(windows == 2 && textures == 0 && records == windows);
}
void msdl_reset(int64_t id) {
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Event event = {.render = {.type = SDL_EVENT_RENDER_DEVICE_RESET, .windowID = (SDL_WindowID)id}};
    require(SDL_PushEvent(&event));
    stage = 4;
}
void msdl_retry(void) { stage = 0; }
#else
static int SDLCALL wake(void *unused) {
    (void)unused;
    SDL_Delay(10);
    SDL_Event e = {.type = SDL_EVENT_QUIT};
    return SDL_PushEvent(&e) ? 0 : 1;
}

static void replay(void) {
    uint8_t *a = msdl_open("first", 64, 64, 1), *b = msdl_open("second", 64, 64, 1);
    require(a && b && msdl_text_input(b, 1) == 0 && msdl_text_input(b, 1) == 0 && keyboards == 1);
    int64_t id = msdl_id(b);
    msdl_trace(msdl_id(a), id);
    char text[32] = {0};
    struct MsdlEvent e = msdl_next(b, 10, text, sizeof text);
    require(e.kind == MSDL_CLOSE && e.window == msdl_id(a));
    msdl_drop(a);
    int kinds[] = {MSDL_DOWN, MSDL_EDIT, MSDL_TEXT, MSDL_UP, MSDL_MOVE, MSDL_PRESS, MSDL_WHEEL,
                   MSDL_CANCEL, MSDL_BLUR, MSDL_UNKNOWN, -1, MSDL_QUIT};
    for (int i = 0; i < 12; ++i) {
        e = msdl_next(b, 0, text, i == 10 ? 1 : sizeof text);
        require(e.kind == kinds[i] && e.timestamp == (uint64_t)(101 + i));
        if (i < 9) require(e.window == id);
        if (i == 0) require(e.key == SDLK_A && e.scan == SDL_SCANCODE_A && e.repeat && e.modifiers == SDL_KMOD_LSHIFT);
        if (i == 1) require(e.bytes == 4 && !memcmp(text, "Méo", 4) && e.start == 1 && e.length == 1);
        if (i == 2) require(e.bytes == 6 && !memcmp(text, "世界", 6));
        if (i == 4) require(e.synthetic && e.x == 12.5 && e.dy == -1);
        if (i == 5) require(e.button == 1 && e.clicks == 2);
        if (i == 6) require(e.dy == -2.5);
        if (i == 7) require(e.device == 17 && e.finger == UINT64_MAX - 5 && e.x == 0.5);
        if (i == 9) require(e.type == SDL_EVENT_USER && !e.window && !e.bytes);
        if (i == 10) require(!memcmp(text, "世界", 6));
    }
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Thread *producer = SDL_CreateThread(wake, "wake", NULL);
    require(producer);
    e = msdl_next(b, 1000, text, sizeof text);
    int status = -1;
    SDL_WaitThread(producer, &status);
    require(!status && e.kind == MSDL_QUIT && e.timestamp > 0);
    for (stage = 6; stage <= 8; ++stage) {
        int64_t rc = stage == 6 ? msdl_fullscreen(b, 1) :
                     stage == 7 ? msdl_minimize(b) : msdl_restore(b);
        require(rc == -1 && !strncmp(message, "denied ", 7));
        require(msdl_id(b) == id && msdl_clear(b, stage) == 0);
        require(msdl_pixel(b, 0, 0) == stage && msdl_present(b) == 0);
    }
    stage = 0;
    msdl_trace(id, id);
    msdl_drop(b);
    balanced();
    b = msdl_open("fresh", 32, 32, 1);
    require(b != NULL);
    for (int i = 0; i < 32; ++i) {
        e = msdl_next(b, 0, text, sizeof text);
        if (!e.kind) break;
        require(e.kind != MSDL_QUIT && e.kind != MSDL_TEXT && e.kind != MSDL_CLOSE);
    }
    msdl_drop(b);
    balanced();
}

static void rejected(void *w, int64_t id) {
    int before = updates + draws + destroys;
    Uint8 rgba[4] = {0, 255, 0, 255};
    require(msdl_update(w, id, rgba, sizeof rgba, 4) == -1);
    require(msdl_draw(w, id, 0, 0) == -1 && msdl_remove(w, id) == -1);
    require(updates + draws + destroys == before);
}

static void recovery(void) {
    uint8_t *a = msdl_open("a", 32, 32, 1), *b = msdl_open("b", 32, 32, 1);
    Uint8 rgba[8] = {255, 0, 0, 255, 0, 255, 0, 255};
    require(a && b);
    require(msdl_texture(a, 0, 1, 1, rgba, 4, 4) == -1);
    require(msdl_texture(a, 1, INT64_MAX, 1, rgba, 4, 4) == -1);
    require(msdl_texture(a, 1, 1, 0, rgba, 4, 4) == -1);
    require(msdl_texture(a, 1, 1, 1, NULL, 4, 4) == -1);
    require(msdl_texture(a, 1, 1, 2, rgba, 8, INT64_MAX) == -1);
    require(msdl_texture(a, 1, 1, 2, rgba, 7, 4) == -1);
    require(msdl_texture(a, 1, 2, 1, rgba, 8, 7) == -1);
    require(!creates && !updates);
    int64_t survivor = msdl_texture(b, 1, 1, 1, rgba, 4, 4);
    require(survivor > 0);
    int stages[] = {1, 9, 10};
    for (int i = 0; i < 3; ++i) {
        stage = stages[i];
        require(msdl_texture(a, 1, 1, 2, rgba, 8, 4) == -1);
        require(strstr(message, i == 0 ? "allocation" : i == 1 ? "denied texture" : "denied upload"));
        require(records == 3 && textures == 1);
        stage = 0;
        int64_t retry = msdl_texture(a, 1, 1, 2, rgba, 8, 4);
        require(retry > 0 && msdl_remove(a, retry) == 0);
        rejected(a, retry);
    }
    int64_t old = msdl_texture(a, 1, 1, 2, rgba, 8, 4);
    require(old > 0 && msdl_texture(a, 1, 1, 1, rgba, 4, 4) > 0);
    rejected(b, old);
    int before = updates;
    require(msdl_update(a, old, rgba, 7, 4) == -1 && updates == before);
    stage = 10;
    require(msdl_update(a, old, rgba, 8, 4) == -1 && textures == 3);
    stage = 0;
    require(msdl_update(a, old, rgba, 8, 4) == 0);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Event loss = {.render = {.type = SDL_EVENT_RENDER_DEVICE_LOST, .windowID = (SDL_WindowID)msdl_id(a)}};
    require(SDL_PushEvent(&loss));
    struct MsdlEvent e = msdl_next(b, 10, NULL, 0);
    require(e.kind == MSDL_RENDER_LOST && e.window == msdl_id(a));
    require(textures == 1 && renderers == 1 && msdl_draw(b, survivor, 0, 0) == 0);
    rejected(a, old);
    stage = 4;
    require(msdl_recreate(a) == -1 && !strcmp(message, "denied renderer"));
    require(msdl_id(a) > 0 && msdl_clear(a, 0) == -1 && msdl_present(a) == -1);
    require(msdl_pixel(a, 0, 0) == -1 && msdl_scale(a, 1, 1) == -1);
    require(msdl_texture(a, 1, 1, 1, rgba, 4, 4) == -1);
    stage = 0;
    require(msdl_recreate(a) == 0 && msdl_clear(a, 42) == 0);
    int64_t fresh = msdl_texture(a, 1, 1, 2, rgba, 8, 4);
    require(fresh > 0 && fresh != old);
    rejected(a, old);
    require(msdl_draw(a, fresh, 1, 1) == 0 && msdl_pixel(a, 0, 0) == 42);
    require(msdl_pixel(a, 1, 1) == 0xff0000 && msdl_pixel(a, 1, 2) == 0x00ff00);
    require(msdl_present(a) == 0);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    loss.type = SDL_EVENT_RENDER_DEVICE_RESET;
    require(SDL_PushEvent(&loss) && msdl_wait(b, 10) == 0);
    require(textures == 1 && renderers == 1);
    msdl_drop(a);
    require(msdl_present(b) == 0);
    msdl_drop(b);
    balanced();
    a = msdl_open("restart", 32, 32, 1);
    require(a && msdl_texture(a, 1, 1, 1, rgba, 4, 4) > fresh);
    rejected(a, fresh);
    msdl_drop(a);
    balanced();
}

int main(void) {
    track();
    recovery();
    replay();
    for (int i = 1; i <= 5; ++i) {
        stage = i;
        require(!msdl_open("fail", 32, 32, 1));
        char error[512] = {0};
        require(msdl_message(error, sizeof error) > 0);
        if (i == 5) require(strstr(error, "expected SDL") != NULL);
        else if (i > 1) require(strstr(error, "denied") != NULL);
        balanced();
        stage = 0;
        uint8_t *live = msdl_open("survivor", 32, 32, 1);
        require(live != NULL);
        stage = i;
        require(!msdl_open("second", 32, 32, 1));
        require(clients && !clients->next && sessions == 1 && windows == 1 && renderers == 1 && records == 1);
        require(msdl_clear(live, 42) == 0 && msdl_pixel(live, 1, 1) == 42);
        stage = 0;
        SDL_Event event = {0};
        event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        event.window.windowID = (SDL_WindowID)msdl_id(live);
        require(SDL_PushEvent(&event));
        int64_t value = 0;
        for (int k = 0; k < 32 && !value; ++k) value = msdl_wait(live, 1);
        require(value == event.window.windowID);
        msdl_drop(live);
        balanced();
    }
    puts("PASS native final 0, SDL final 0 blocks and bytes");
    return 0;
}
#endif
