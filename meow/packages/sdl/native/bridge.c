/* Independent translation unit. Only the SDL main thread may own windows.
   The package owns SDL startup through final shutdown. No host-owned SDL. */
#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "bridge.h"
#include "version.h"

#if SDL_VERSION != SDL_VERSIONNUM(3, 4, 22)
#error "Meo sdl requires SDL 3.4.22 headers"
#endif

typedef struct MsdlTexture {
    SDL_Texture *image;
    int64_t id;
    int width, height;
    struct MsdlTexture *next;
} MsdlTexture;

typedef struct MsdlWindow {
    SDL_Window *window;
    SDL_Renderer *renderer;
    MsdlTexture *textures;
    struct MsdlWindow *next;
    SDL_WindowID id;
    bool typing;
} MsdlWindow;

/* Main thread only. The global event queue can report loss for a window
   other than the one pumping events. Unlink each owner before destruction. */
static MsdlWindow *clients;
static int64_t last_texture;
static _Thread_local char message[512];

static int64_t failed(const char *reason) {
    SDL_utf8strlcpy(message, reason, sizeof message);
    return -1;
}

/* Values match the explicit Meo EventKind numbers. There are no borrowed
   pointers in the result. SDL3 owns event text until the next pump. */
enum {
    MSDL_NONE, MSDL_UNKNOWN, MSDL_QUIT, MSDL_CLOSE, MSDL_RESIZE, MSDL_PIXELS,
    MSDL_SCALE, MSDL_EXPOSE, MSDL_FOCUS, MSDL_BLUR, MSDL_DOWN, MSDL_UP,
    MSDL_TEXT, MSDL_EDIT, MSDL_MOVE, MSDL_PRESS, MSDL_RELEASE, MSDL_WHEEL,
    MSDL_TOUCH, MSDL_DRAG, MSDL_LIFT, MSDL_CANCEL, MSDL_RESTORE, MSDL_MINIMIZE,
    MSDL_RENDER_RESET, MSDL_RENDER_LOST
};

#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
#define MSDL_MOBILE 1
#define MSDL_RENDERER NULL
#include "mobile.h"
#else
#define MSDL_RENDERER "software"
#endif

int64_t msdl_message(void *out, int64_t capacity) {
    size_t length = strlen(message);
    if (!out || capacity < (int64_t)length) return 0;
    memcpy(out, message, length);
    return (int64_t)length;
}

static void remove_texture(MsdlTexture **link) {
    MsdlTexture *t = *link;
    *link = t->next;
    SDL_DestroyTexture(t->image);
    free(t);
}

static void discard_renderer(MsdlWindow *w) {
    while (w->textures) remove_texture(&w->textures);
    if (w->renderer) SDL_DestroyRenderer(w->renderer);
    w->renderer = NULL;
}

static void destroy(MsdlWindow *w) {
    if (w->typing && !SDL_StopTextInput(w->window))
        fprintf(stderr, "SDL text input shutdown failed: %s\n", SDL_GetError());
    discard_renderer(w);
    if (w->window) SDL_DestroyWindow(w->window);
    free(w);
}

uint8_t *msdl_open(const char *title, int64_t width, int64_t height, int64_t hidden) {
    if (SDL_GetVersion() != SDL_VERSION) {
        failed("expected SDL 3.4.22");
        return NULL;
    }
    if (!title || width < 1 || height < 1 || width > 16384 || height > 16384) {
        failed("invalid window arguments");
        return NULL;
    }
#ifdef MSDL_MOBILE
    if (clients) {
        failed("mobile host already has a window");
        return NULL;
    }
#endif
    if ((clients && !SDL_IsMainThread()) || (!clients && SDL_WasInit(0))) {
        failed("SDL video requires exclusive main-thread ownership");
        return NULL;
    }
    MsdlWindow *w = calloc(1, sizeof *w);
    if (!w) {
        failed("window allocation failed");
        return NULL;
    }
    if (!clients) SDL_SetMainReady();
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        failed(SDL_GetError());
        free(w);
        if (!clients) SDL_Quit();
        return NULL;
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (hidden ? SDL_WINDOW_HIDDEN : 0);
#ifdef MSDL_MOBILE
    flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif
    w->window = SDL_CreateWindow(title, (int)width, (int)height, flags);
    if (w->window) w->id = SDL_GetWindowID(w->window);
    if (w->id) w->renderer = SDL_CreateRenderer(w->window, MSDL_RENDERER);
    bool ready = w->renderer != NULL;
#ifdef MSDL_MOBILE
    if (ready) ready = mobile_start();
#endif
    if (!ready) {
        failed(SDL_GetError());
        destroy(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        if (!clients) SDL_Quit();
        return NULL;
    }
    w->next = clients;
    clients = w;
    return (uint8_t *)w;
}

void msdl_drop(uint8_t *owner) {
    if (!owner) return;
    if (!clients || !SDL_IsMainThread()) abort();
    MsdlWindow **link = &clients;
    while (*link && *link != (MsdlWindow *)owner) link = &(*link)->next;
    if (!*link) abort();
    *link = (*link)->next;
#ifdef MSDL_MOBILE
    mobile_stop();
#endif
    destroy((MsdlWindow *)owner);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    if (!clients) SDL_Quit();
}

static MsdlWindow *checked(void *handle) {
    if (!handle || !SDL_IsMainThread()) {
        failed("window is closed or accessed off the SDL thread");
        return NULL;
    }
    return handle;
}

int64_t msdl_id(void *handle) {
    MsdlWindow *w = checked(handle);
    return w ? (int64_t)w->id : -1;
}

static MsdlWindow *drawable(void *handle) {
    MsdlWindow *w = checked(handle);
    if (w && !w->renderer) {
        failed("renderer unavailable, call recreateRenderer");
        return NULL;
    }
    return w;
}

int64_t msdl_recreate(void *handle) {
    MsdlWindow *w = checked(handle);
    if (!w) return -1;
    discard_renderer(w);
    w->renderer = SDL_CreateRenderer(w->window, MSDL_RENDERER);
    return w->renderer ? 0 : failed(SDL_GetError());
}

static SDL_Renderer *color(void *handle, int64_t rgb) {
    MsdlWindow *w = drawable(handle);
    if (!w) return NULL;
    if (rgb < 0 || rgb > 0xffffff) {
        failed("expected RGB in 0..0xffffff");
        return NULL;
    }
    if (!SDL_SetRenderDrawColor(w->renderer, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255)) {
        failed(SDL_GetError());
        return NULL;
    }
    return w->renderer;
}

int64_t msdl_clear(void *handle, int64_t rgb) {
    SDL_Renderer *r = color(handle, rgb);
    if (!r) return -1;
    return SDL_RenderClear(r) ? 0 : failed(SDL_GetError());
}

/* Bound integer coordinates before SDL's single-precision conversion. */
static int coordinate(int64_t x) { return x >= -1048576 && x <= 1048576; }

/* Both formats have four bytes per pixel. Require the entire pitched span,
   including final padding. Division avoids an unchecked pitch * height. */
static bool valid_pixels(int64_t width, int64_t height, const void *pixels,
                         int64_t capacity, int64_t pitch) {
    if (width < 1 || width > 16384 || height < 1 || height > 16384) {
        failed("texture dimensions must be between 1 and 16384");
        return false;
    }
    if (pitch < width * 4 || pitch > INT_MAX) {
        failed("invalid texture pitch");
        return false;
    }
    if (!pixels || capacity < 0 || capacity / pitch < height) {
        failed("texture buffer too short");
        return false;
    }
    return true;
}

int64_t msdl_texture(void *handle, int64_t format, int64_t width, int64_t height,
                     void *pixels, int64_t capacity, int64_t pitch) {
    MsdlWindow *w = drawable(handle);
    if (!w) return -1;
    SDL_PixelFormat layout;
    switch (format) {
    case 1: layout = SDL_PIXELFORMAT_RGBA32; break;
    case 2: layout = SDL_PIXELFORMAT_BGRA32; break;
    default: return failed("unsupported texture format");
    }
    if (!valid_pixels(width, height, pixels, capacity, pitch)) return -1;
    if (last_texture == INT64_MAX) return failed("texture identities exhausted");
    MsdlTexture *t = calloc(1, sizeof *t);
    if (!t) return failed("texture allocation failed");
    t->width = (int)width;
    t->height = (int)height;
    t->image = SDL_CreateTexture(w->renderer, layout, SDL_TEXTUREACCESS_STATIC, t->width, t->height);
    if (!t->image || !SDL_UpdateTexture(t->image, NULL, pixels, (int)pitch)) {
        failed(SDL_GetError());
        if (t->image) SDL_DestroyTexture(t->image);
        free(t);
        return -1;
    }
    /* Never reuse IDs, even after the final SDL_Quit or a failed recreation. */
    t->id = ++last_texture;
    t->next = w->textures;
    w->textures = t;
    return t->id;
}

static MsdlTexture **lookup(void *handle, int64_t id) {
    MsdlWindow *w = drawable(handle);
    if (!w) return NULL;
    for (MsdlTexture **link = &w->textures; *link; link = &(*link)->next) {
        if ((*link)->id == id) return link;
    }
    failed("expired texture or wrong renderer");
    return NULL;
}

#include "triangles.h"

int64_t msdl_update(void *handle, int64_t id, void *pixels, int64_t capacity, int64_t pitch) {
    MsdlTexture **link = lookup(handle, id);
    if (!link) return -1;
    MsdlTexture *t = *link;
    if (!valid_pixels(t->width, t->height, pixels, capacity, pitch)) return -1;
    return SDL_UpdateTexture(t->image, NULL, pixels, (int)pitch) ? 0 : failed(SDL_GetError());
}

int64_t msdl_draw(void *handle, int64_t id, int64_t x, int64_t y) {
    MsdlTexture **link = lookup(handle, id);
    if (!link) return -1;
    if (!coordinate(x) || !coordinate(y)) return failed("texture position out of range");
    MsdlTexture *t = *link;
    SDL_FRect dst = {(float)x, (float)y, (float)t->width, (float)t->height};
    MsdlWindow *w = handle;
    return SDL_RenderTexture(w->renderer, t->image, NULL, &dst) ? 0 : failed(SDL_GetError());
}

int64_t msdl_remove(void *handle, int64_t id) {
    MsdlTexture **link = lookup(handle, id);
    if (!link) return -1;
    remove_texture(link);
    return 0;
}

int64_t msdl_line(void *handle, int64_t x, int64_t y, int64_t x2, int64_t y2, int64_t rgb) {
    if (!coordinate(x) || !coordinate(y) || !coordinate(x2) || !coordinate(y2))
        return failed("line out of range");
    SDL_Renderer *r = color(handle, rgb);
    if (!r) return -1;
    return SDL_RenderLine(r, (float)x, (float)y, (float)x2, (float)y2) ? 0 : failed(SDL_GetError());
}

int64_t msdl_rect(void *handle, int64_t x, int64_t y, int64_t width, int64_t height, int64_t rgb) {
    if (!coordinate(x) || !coordinate(y) || width < 1 || height < 1 ||
        !coordinate(width) || !coordinate(height)) return failed("rectangle out of range");
    SDL_Renderer *r = color(handle, rgb);
    if (!r) return -1;
    SDL_FRect rect = {(float)x, (float)y, (float)width, (float)height};
    return SDL_RenderFillRect(r, &rect) ? 0 : failed(SDL_GetError());
}

int64_t msdl_pixel(void *handle, int64_t x, int64_t y) {
    MsdlWindow *w = drawable(handle);
    if (!w) return -1;
    if (x < 0 || y < 0 || !coordinate(x) || !coordinate(y)) return failed("pixel out of range");
    SDL_Rect area = {(int)x, (int)y, 1, 1};
    SDL_Surface *s = SDL_RenderReadPixels(w->renderer, &area);
    if (!s) return failed(SDL_GetError());
    Uint8 red, green, blue, alpha;
    int64_t value = SDL_ReadSurfacePixel(s, 0, 0, &red, &green, &blue, &alpha)
        ? (red << 16) | (green << 8) | blue : failed(SDL_GetError());
    SDL_DestroySurface(s);
    return value;
}

int64_t msdl_present(void *handle) {
    MsdlWindow *w = drawable(handle);
    if (!w) return -1;
    return SDL_RenderPresent(w->renderer) ? 0 : failed(SDL_GetError());
}

struct MsdlDisplay msdl_display(void *handle) {
    MsdlWindow *w = checked(handle);
    if (!w) return (struct MsdlDisplay){0};
    SDL_DisplayID id = SDL_GetDisplayForWindow(w->window);
    SDL_Rect bounds;
    int width, height, pw, ph;
    if (!id || !SDL_GetDisplayBounds(id, &bounds) ||
        !SDL_GetWindowSize(w->window, &width, &height) ||
        !SDL_GetWindowSizeInPixels(w->window, &pw, &ph)) {
        failed(SDL_GetError());
        return (struct MsdlDisplay){0};
    }
    float density = SDL_GetWindowPixelDensity(w->window);
    float scale = density > 0 ? SDL_GetWindowDisplayScale(w->window) : 0;
    if (!(scale > 0)) {
        failed(SDL_GetError());
        return (struct MsdlDisplay){0};
    }
    SDL_WindowFlags flags = SDL_GetWindowFlags(w->window);
#ifdef MSDL_MOBILE
    if (atomic_load(&background)) flags |= SDL_WINDOW_MINIMIZED;
    else if (!mobile_size(w,&width,&height,&pw,&ph)) {
        failed(SDL_GetError());
        return (struct MsdlDisplay){0};
    }
#endif
    return (struct MsdlDisplay){id, bounds.x, bounds.y, bounds.w, bounds.h,
        width, height, pw, ph, density, scale, !!(flags & SDL_WINDOW_FULLSCREEN),
        !!(flags & SDL_WINDOW_MINIMIZED)};
}

/* Window managers can reject or constrain a request. Query the actual
   result after synchronizing, never cache the requested dimensions. */
static int64_t sync_window(MsdlWindow *w, bool requested) {
    if (!requested) return failed(SDL_GetError());
    SDL_ClearError();
    if (!SDL_SyncWindow(w->window)) {
        const char *detail = SDL_GetError();
        return failed(*detail ? detail : "window synchronization timed out");
    }
    return 0;
}

int64_t msdl_display_count(void *handle) {
    if (!checked(handle)) return -1;
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    if (!ids) return failed(SDL_GetError());
    SDL_free(ids);
    return count;
}

int64_t msdl_center(void *handle, int64_t index) {
    MsdlWindow *w = checked(handle);
    if (!w) return -1;
    int count = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&count);
    if (!ids) return failed(SDL_GetError());
    SDL_DisplayID id = index >= 0 && index < count ? ids[index] : 0;
    SDL_free(ids);
    if (!id) return failed("display index out of range");
    int pos = (int)SDL_WINDOWPOS_CENTERED_DISPLAY(id);
    if (sync_window(w, SDL_SetWindowPosition(w->window, pos, pos)) < 0) return -1;
    return id;
}

int64_t msdl_resize(void *handle, int64_t width, int64_t height) {
    MsdlWindow *w = checked(handle);
    if (!w) return -1;
    if (width < 1 || height < 1 || width > 16384 || height > 16384)
        return failed("dimensions must be between 1 and 16384");
    return sync_window(w, SDL_SetWindowSize(w->window, (int)width, (int)height));
}

int64_t msdl_fullscreen(void *handle, int64_t enabled) {
    MsdlWindow *w = checked(handle);
    return w ? sync_window(w, SDL_SetWindowFullscreen(w->window, enabled != 0)) : -1;
}

int64_t msdl_minimize(void *handle) {
    MsdlWindow *w = checked(handle);
    return w ? sync_window(w, SDL_MinimizeWindow(w->window)) : -1;
}

int64_t msdl_restore(void *handle) {
    MsdlWindow *w = checked(handle);
    return w ? sync_window(w, SDL_RestoreWindow(w->window)) : -1;
}

int64_t msdl_scale(void *handle, double x, double y) {
    MsdlWindow *w = drawable(handle);
    if (!w) return -1;
    if (!(x >= 1.0/256 && x <= 256 && y >= 1.0/256 && y <= 256))
        return failed("render scale out of range");
    return SDL_SetRenderScale(w->renderer, (float)x, (float)y) ? 0 : failed(SDL_GetError());
}

int64_t msdl_text_input(void *handle, int64_t enabled) {
    MsdlWindow *w = checked(handle);
    if (!w) return -1;
#ifdef MSDL_MOBILE
    // Android Back can stop input in SDL without going through this owner.
    if (w->typing && !SDL_TextInputActive(w->window)) {
        w->typing = false;
        atomic_store(&editor,0);
    }
#endif
    if (w->typing == (enabled != 0)) return 0;
#ifdef MSDL_MOBILE
    if (enabled) atomic_store(&editor,atomic_fetch_add(&serial,1)+1);
#endif
    if (!(enabled ? SDL_StartTextInput(w->window) : SDL_StopTextInput(w->window))) {
#ifdef MSDL_MOBILE
        if (enabled) atomic_store(&editor,0);
#endif
        return failed(SDL_GetError());
    }
#ifdef MSDL_MOBILE
    if (!enabled) atomic_store(&editor,0);
#endif
    w->typing = enabled != 0;
    return 0;
}

static int64_t copy_text(void *out, int64_t capacity, const char *text) {
    if (!text) return failed("missing SDL text");
    size_t n = strlen(text);
    if (capacity < 0 || n > (uint64_t)capacity || (!out && n))
        return failed("text exceeds destination capacity");
    if (n) memcpy(out, text, n);
    return (int64_t)n;
}

int64_t msdl_clipboard_read(void *handle, void *out, int64_t capacity) {
    if (!checked(handle)) return -1;
    SDL_ClearError();
    char *text = SDL_GetClipboardText();
    int64_t n = !text || (!*text && *SDL_GetError()) ? failed(SDL_GetError())
        : copy_text(out, capacity, text);
    SDL_free(text);
    return n;
}

int64_t msdl_clipboard_write(void *handle, const char *text) {
    if (!checked(handle)) return -1;
    return SDL_SetClipboardText(text) ? 0 : failed(SDL_GetError());
}

static void renderer_event(const SDL_Event *e) {
    if (e->type != SDL_EVENT_RENDER_DEVICE_RESET && e->type != SDL_EVENT_RENDER_DEVICE_LOST)
        return;
    for (MsdlWindow *w = clients; w; w = w->next) {
        if (w->id == e->render.windowID) {
            discard_renderer(w);
            break;
        }
    }
}

struct MsdlEvent msdl_next(void *handle, int64_t ms, void *out, int64_t capacity) {
    struct MsdlEvent result = {.kind = -1};
    if (!checked(handle)) return result;
#ifdef MSDL_MOBILE
    if (atomic_exchange(&delivery_failed,false)) {
        failed("could not queue mobile composition");
        return result;
    }
#endif
    if (ms < 0 || ms > 1000) {
        failed("wait out of range");
        return result;
    }
    SDL_Event e;
    if (!(ms ? SDL_WaitEventTimeout(&e, (Sint32)ms) : SDL_PollEvent(&e)))
        return (struct MsdlEvent){0};
    result.type = e.type;
    result.timestamp = e.common.timestamp;
#ifdef MSDL_MOBILE
    if (mobile_event(handle,&e,&result,out,capacity)) return result;
#endif
    renderer_event(&e);
    if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST)
        result.window = e.window.windowID;
    switch (e.type) {
    case SDL_EVENT_RENDER_DEVICE_RESET: case SDL_EVENT_RENDER_DEVICE_LOST:
        result.kind = e.type == SDL_EVENT_RENDER_DEVICE_RESET ? MSDL_RENDER_RESET : MSDL_RENDER_LOST;
        result.window = e.render.windowID;
        break;
    case SDL_EVENT_QUIT: result.kind = MSDL_QUIT; break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: result.kind = MSDL_CLOSE; break;
    case SDL_EVENT_WINDOW_RESIZED: result.kind = MSDL_RESIZE; break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: result.kind = MSDL_PIXELS; break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: result.kind = MSDL_SCALE; break;
    case SDL_EVENT_WINDOW_EXPOSED: result.kind = MSDL_EXPOSE; break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: result.kind = MSDL_FOCUS; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: result.kind = MSDL_BLUR; break;
    case SDL_EVENT_WINDOW_RESTORED: result.kind = MSDL_RESTORE; break;
    case SDL_EVENT_WINDOW_MINIMIZED: result.kind = MSDL_MINIMIZE; break;
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
        result.kind = e.type == SDL_EVENT_KEY_DOWN ? MSDL_DOWN : MSDL_UP;
        result.window = e.key.windowID;
        result.device = e.key.which;
        result.scan = e.key.scancode;
        result.key = e.key.key;
        result.modifiers = e.key.mod;
        result.repeat = e.key.repeat;
        break;
    case SDL_EVENT_TEXT_INPUT:
        result.kind = MSDL_TEXT;
        result.window = e.text.windowID;
        result.bytes = copy_text(out, capacity, e.text.text);
        break;
    case SDL_EVENT_TEXT_EDITING:
        result.kind = MSDL_EDIT;
        result.window = e.edit.windowID;
        result.start = e.edit.start;
        result.length = e.edit.length;
        result.bytes = copy_text(out, capacity, e.edit.text);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        result.kind = MSDL_MOVE;
        result.window = e.motion.windowID;
        result.device = e.motion.which;
        result.synthetic = e.motion.which == SDL_TOUCH_MOUSEID;
        result.x = e.motion.x; result.y = e.motion.y;
        result.dx = e.motion.xrel; result.dy = e.motion.yrel;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
        result.kind = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? MSDL_PRESS : MSDL_RELEASE;
        result.window = e.button.windowID;
        result.device = e.button.which;
        result.synthetic = e.button.which == SDL_TOUCH_MOUSEID;
        result.x = e.button.x; result.y = e.button.y;
        result.button = e.button.button;
        result.clicks = e.button.clicks;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        result.kind = MSDL_WHEEL;
        result.window = e.wheel.windowID;
        result.device = e.wheel.which;
        result.synthetic = e.wheel.which == SDL_TOUCH_MOUSEID;
        result.x = e.wheel.mouse_x; result.y = e.wheel.mouse_y;
        result.dx = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.x : e.wheel.x;
        result.dy = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
        break;
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
        result.kind = e.type == SDL_EVENT_FINGER_DOWN ? MSDL_TOUCH :
            e.type == SDL_EVENT_FINGER_MOTION ? MSDL_DRAG :
            e.type == SDL_EVENT_FINGER_UP ? MSDL_LIFT : MSDL_CANCEL;
        result.window = e.tfinger.windowID;
        result.device = e.tfinger.touchID;
        result.finger = e.tfinger.fingerID;
        result.synthetic = e.tfinger.touchID == SDL_MOUSE_TOUCHID;
        result.x = e.tfinger.x; result.y = e.tfinger.y;
        result.dx = e.tfinger.dx; result.dy = e.tfinger.dy;
        break;
    default: result.kind = MSDL_UNKNOWN; break;
    }
    if (result.bytes < 0) result.kind = -1;
    return result;
}

/* Compatibility path: one event, no text delivery. */
int64_t msdl_wait(void *handle, int64_t ms) {
    if (!checked(handle)) return -1;
    if (ms < 0 || ms > 1000) return failed("wait out of range");
    SDL_Event event;
    if (!SDL_WaitEventTimeout(&event, (Sint32)ms)) return 0;
    renderer_event(&event);
    if (event.type == SDL_EVENT_QUIT) return -2;
    if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return event.window.windowID;
    return 0;
}
