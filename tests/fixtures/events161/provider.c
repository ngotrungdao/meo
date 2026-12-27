#include "vendor.h"
#include <stdlib.h>

struct Stream { Notify notify; void *context; int generation; };
static struct Stream source;
static int reject_start, starts, stops;

struct Stream *listen_events(Notify notify, void *context) {
    if (source.notify) abort();
    if (reject_start) { reject_start = 0; return NULL; }
    source = (struct Stream){notify, context, 1};
    ++starts;
    return &source;
}

void detach_events(struct Stream *s, void (*done)(void *), void *context) {
    if (s != &source || source.context != context || !s->notify) abort();
    ++stops;
    source = (struct Stream){0};
    done(context);
}

int current_object(struct Stream *s, int slot, int generation) {
    return s == &source && slot == 7 && generation == s->generation;
}

int command(int n) {
    if (n == -1) { reject_start = 1; return 0; }
    if (!source.notify) abort();
    if (n == -2) { ++source.generation; return 0; }
    char bytes[9] = {'A', 0, (char)0xc3, (char)0xa9};
    struct Notice e = {7, source.generation, n >= 10 && n <= 13 ? 2 : 1,
                       n == 14 ? 0xffffffffu : (unsigned)n, bytes, 4, (const unsigned char *)bytes};
    if (n == -3) e.length = 9;
    if (n == -4) e.length = -1;
    if (n == -5) e.text = NULL;
    if (n == -6) bytes[2] = (char)0xc0;
    source.notify(source.context, &e);
    bytes[0] = 'Z';
    return 0;
}

int balance(void) {
    return starts == stops && !source.notify ? stops : -1;
}
