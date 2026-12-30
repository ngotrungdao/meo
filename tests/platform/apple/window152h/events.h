/* One bounded queue per window. UI callbacks only append copied integers. */
#pragma once
#include <stdint.h>
#include <limits.h>
typedef struct {
    int64_t id, queue[4];
    unsigned head, count;
    int closed, drawing, clicks, overflow, reentry, cancel;
} Events;
static int64_t serial, owners;
static int widget_begin(Events *e) {
    if (serial == INT64_MAX) return 0;
    e->id = ++serial;
    ++owners;
    return 1;
}
static int widget_post(Events *e, int64_t id, int64_t value) {
    if (e->closed || e->id != id) return 2;
    if (e->count == 4) { e->overflow = 1; return 1; }
    e->queue[(e->head + e->count++) % 4] = value;
    return 0;
}
static void widget_revoke(Events *e) {
    e->closed = 1;
    e->count = e->overflow = 0;
}
static int64_t widget_next_event(Events *e) {
    if (e->drawing) { e->reentry = 1; return -5; }
    if (e->closed) return -2;
    if (e->count) {
        int64_t result = e->queue[e->head];
        e->head = (e->head + 1) % 4;
        --e->count;
        return result;
    }
    if (e->overflow) { e->overflow = 0; return -1; }
    return 0;
}
static void widget_click(Events *e) {
    if (!e->closed && e->clicks < INT_MAX && widget_post(e, e->id, 1) == 0) ++e->clicks;
}
static void widget_inject(Events *e, int64_t op) {
    if (op == 4) {
        for (int i = 0; i < 5; i++) widget_post(e, e->id, 10+i);
    } else if (op == 5) widget_revoke(e);
    else if (op == 6) e->cancel = 1;
    else if (op < 0 && op != INT64_MIN) widget_post(e, -op, 99);
}
