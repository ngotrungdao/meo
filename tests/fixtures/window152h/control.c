#include "events.h"
struct Desk { Events events; };
static void mc_release(Desk *p) { widget_revoke(&p->events); --owners; free(p); }
static Desk *mc_Desk_c_newWindow_(int64_t mode) {
    if (mode == 1 || !MB_THREAD()) return NULL;
    Desk *p = calloc(1, sizeof *p);
    if (!p || !widget_begin(&p->events)) { free(p); return NULL; }
    if (mode != 0) { mc_release(p); return NULL; }
    return p;
}
#define RESULT(n) ((struct MbAnswer){0,(n),0})
#define CHECK(box) if (!MB_THREAD() || !(box)) return (struct MbAnswer){.status=-5}
struct MbAnswer mb_Desk_c_live(void) { CHECK(1); return RESULT(owners); }
struct MbAnswer mb_Desk_i_poll(struct MbOwner_Desk *box) {
    CHECK(box);
    return RESULT(widget_next_event(&box->object->events));
}
struct MbAnswer mb_Desk_i_ticket(struct MbOwner_Desk *box) {
    CHECK(box);
    return RESULT(box->object->events.id);
}
struct MbAnswer mb_Desk_i_draw(struct MbOwner_Desk *box) {
    CHECK(box);
    Events *e = &box->object->events;
    if (e->closed) return RESULT(-2);
    e->drawing = 1;
    unsigned char pixels[16] = {0};
    pixels[5] = pixels[6] = pixels[9] = pixels[10] = 1;
    int red = 0;
    for (int i=0; i<16; ++i) red += pixels[i];
    if (widget_next_event(e) != -5) abort();
    if (e->cancel) widget_revoke(e);
    e->drawing = 0;
    return RESULT(e->closed ? -2 : red + (int64_t)e->clicks);
}
struct MbAnswer mb_Desk_i_perform_(struct MbOwner_Desk *box, int64_t op) {
    CHECK(box);
    Events *e = &box->object->events;
    if (op == 1) widget_click(e);
    else if (op == 2) widget_post(e,e->id,65);
    else if (op == 3) widget_post(e,e->id,3);
    else widget_inject(e,op);
    return RESULT(0);
}
