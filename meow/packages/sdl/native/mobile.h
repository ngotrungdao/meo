/* Single mobile SDL main thread. A platform editor may send marked text
   from its UI thread. Copy it inline, with no pointer to a view or string. */
#include <stdatomic.h>
static atomic_uint editor, serial, senders;
static atomic_bool background, delivery_failed;
static atomic_uint edit_type;
typedef struct {
    SDL_UserEvent event;
    char text[sizeof(SDL_Event) - sizeof(SDL_UserEvent)];
} Marked;
_Static_assert(sizeof(Marked) == sizeof(SDL_Event), "SDL event payload");

unsigned msdl_editor(void) { return atomic_load(&editor); }

void msdl_preedit(unsigned ticket, const char *text, size_t size) {
    if (!ticket || !text) return;
    atomic_fetch_add(&senders,1);
    if (ticket != msdl_editor()) {
        atomic_fetch_sub(&senders,1);
        return;
    }
    Marked m = {0};
    m.event.type = atomic_load(&edit_type);
    m.event.code = (Sint32)ticket;
    // Preview is bounded independently of the eventual committed text.
    if (size < sizeof m.text) memcpy(m.text,text,size);
    else memcpy(m.text,"...",3);
    SDL_Event event;
    memcpy(&event,&m,sizeof event);
    if (!SDL_PushEvent(&event)) atomic_store(&delivery_failed,true);
    atomic_fetch_sub(&senders,1);
}

static bool SDLCALL app_watch(void *unused, SDL_Event *e) {
    (void)unused;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_TERMINATING) {
        atomic_store(&background,true);
        atomic_store(&editor,0);
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        atomic_store(&background,false);
    }
    return true;
}

static bool mobile_start(void) {
    Uint32 type = SDL_RegisterEvents(1);
    if (!type) return false;
    atomic_store(&edit_type,type);
    atomic_store(&background,false);
    atomic_store(&delivery_failed,false);
    return SDL_AddEventWatch(app_watch,NULL);
}

static void mobile_stop(void) {
    atomic_store(&editor,0);
    // A Java input connection may already have acquired the old ticket.
    while (atomic_load(&senders)) SDL_Delay(1);
    SDL_RemoveEventWatch(app_watch,NULL);
    SDL_FlushEvent(atomic_load(&edit_type));
}

static bool mobile_size(MsdlWindow *w, int *width, int *height, int *pw, int *ph) {
    SDL_Rect safe;
    if (!SDL_GetWindowSafeArea(w->window,&safe)) return false;
    if (*width <= 0 || *height <= 0 || *pw <= 0 || *ph <= 0 || safe.w <= 0 || safe.h <= 0) {
        *width = *height = 0;
        return true;
    }
    double sx = (double)*pw / *width, sy = (double)*ph / *height;
    SDL_Rect pixels = {(int)(safe.x*sx),(int)(safe.y*sy),(int)(safe.w*sx),(int)(safe.h*sy)};
    if (!SDL_SetRenderViewport(w->renderer,&pixels)) return false;
    *pw = pixels.w;
    *ph = pixels.h;
    *width = safe.w <= safe.h ? 480 : (int)(420.0 * safe.w / safe.h);
    *height = safe.w <= safe.h ? (int)(480.0 * safe.h / safe.w) : 420;
    return true;
}

static bool mobile_event(MsdlWindow *w, SDL_Event *e, struct MsdlEvent *out,
                         void *bytes, int64_t capacity) {
    if (e->type == atomic_load(&edit_type)) {
        Marked m;
        memcpy(&m,e,sizeof m);
        if (!msdl_editor() || (unsigned)m.event.code != msdl_editor()) {
            *out = (struct MsdlEvent){0};
            return true;
        }
        size_t len = strnlen(m.text,sizeof m.text);
        if (!bytes || capacity < (int64_t)len || len == sizeof m.text) {
            out->kind = failed("marked text exceeds capacity");
            return true;
        }
        memcpy(bytes,m.text,len);
        out->kind = MSDL_EDIT;
        out->window = w->id;
        out->bytes = (int64_t)len;
        return true;
    }
    switch (e->type) {
    case SDL_EVENT_TERMINATING: out->kind = MSDL_QUIT; break;
    case SDL_EVENT_WILL_ENTER_BACKGROUND: out->kind = MSDL_MINIMIZE; break;
    case SDL_EVENT_DID_ENTER_FOREGROUND: out->kind = MSDL_RESTORE; break;
    case SDL_EVENT_WINDOW_SAFE_AREA_CHANGED: out->kind = MSDL_RESIZE; break;
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: {
        SDL_Rect safe;
        int ww,wh;
        if (!SDL_GetWindowSize(w->window,&ww,&wh) || !SDL_GetWindowSafeArea(w->window,&safe)) {
            out->kind = failed(SDL_GetError());
            return true;
        }
        if (safe.w <= 0 || safe.h <= 0) {
            out->kind = MSDL_CANCEL;
            break;
        }
        e->tfinger.x = (e->tfinger.x*ww-safe.x)/safe.w;
        e->tfinger.y = (e->tfinger.y*wh-safe.y)/safe.h;
        return false;
    }
    default: return false;
    }
    out->window = w->id;
    return true;
}
