/* A deterministic deferred device. Only the worker advances it. */
#include "provider.h"
#include <stdatomic.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <poll.h>
#endif

struct Slot {
    _Alignas(8) uint8_t bytes[17];
    uint64_t id;
    int reserved, busy, final, cancelled, drained, step, direction;
};
struct Port { int mode; struct Slot *slot; };
struct Device { struct Port port; struct Slot slot; };
static atomic_int opened, closed, pending, waiting, cancels, drains, acknowledgements, retires;
static atomic_int peak, starts, deferred;
static int refuse_open;

struct Port *openPort(int mode) {
    struct Device *d = refuse_open ? NULL : calloc(1, sizeof *d);
    if (!d) return NULL;
    d->port.mode = mode;
    d->port.slot = &d->slot;
    d->slot.bytes[0] = 40;
    ++opened;
    return &d->port;
}
void closePort(struct Port *p) {
    if (!p || p->slot->reserved || p->slot->busy) abort();
    ++closed;
    free(p);
}
int waitingPort(void) { return atomic_load(&waiting); }
int releasedPorts(void) { return atomic_load(&closed); }
int samplePort(const struct Port *p) { return p->slot->bytes[0]; }

uint64_t reserveSlot(const struct Port *p, int64_t n, uint8_t **out) {
    struct Slot *s = p->slot;
    if (n <= 0 || n > 16 || s->reserved || s->id == UINT64_MAX || p->mode == 8) return 0;
    s->reserved = (int)n;
    s->final = s->cancelled = s->drained = s->step = 0;
    int now = ++pending;
    if (now > atomic_load(&peak)) atomic_store(&peak, now);
    *out = s->bytes + (p->mode == 7);
    return ++s->id;
}
int submitSlot(const struct Port *p, uint64_t id, int64_t n, int direction) {
    struct Slot *s = p->slot;
    if (s->id != id || s->reserved != n || s->busy || direction < 1 || direction > 4) abort();
    if (p->mode == 1) return 0;
    s->busy = 1;
    s->direction = direction;
    ++starts;
    return p->mode == 10 ? -1 : 1;
}
int nextSlot(const struct Port *p, uint64_t id, uint64_t *notice, int64_t *count) {
    struct Slot *s = p->slot;
    if (s->id != id || !s->busy || s->final) abort();
    ++s->step;
    if (p->mode == 5 || p->mode == 6) {
        atomic_store(&waiting, 1);
#ifdef _WIN32
        Sleep(1);
#else
        (void)poll(NULL, 0, 1);
#endif
        return 0;
    }
    if (p->mode == 4) return -1;
    if (p->mode == 9) return 0;
    *notice = p->mode == 3 && s->step == 1 ? id - 1 : id;
    *count = p->mode == 2 ? s->reserved + 1 : 1;
    /* This read and the final write in drain are both after submit returns. */
    if (s->direction == 2 && s->bytes[0] != 0) abort();
    if (*notice == id && s->direction != 1) {
        s->bytes[0] = s->direction == 2 ? 41 : (uint8_t)(s->bytes[0] + 1);
        s->bytes[s->reserved - 1] = s->reserved > 1 ? 99 : s->bytes[0];
    }
    return 1;
}
static void acknowledge(struct Slot *s) {
    if (s->final || !s->busy) abort();
    if (s->direction != 1) ++s->bytes[0];
    ++acknowledgements;
    s->final = 1;
}
void cancelSlot(const struct Port *p, uint64_t id) {
    struct Slot *s = p->slot;
    if (!s->busy || s->id != id || s->cancelled++) abort();
    ++cancels;
    if (p->mode == 5) acknowledge(s);
}
void drainSlot(const struct Port *p, uint64_t id) {
    struct Slot *s = p->slot;
    if (!s->busy || s->id != id || s->drained++) abort();
    if (!s->final) acknowledge(s);
    if (s->cancelled && (p->mode == 5 || p->mode == 6)) ++deferred;
    ++drains;
    s->busy = 0;
    atomic_store(&waiting, 0);
}
void retireSlot(const struct Port *p, uint64_t id) {
    struct Slot *s = p->slot;
    if (s->id != id || !s->reserved || s->busy || s->drained != s->final) abort();
    s->reserved = 0;
    --pending;
    ++retires;
}
