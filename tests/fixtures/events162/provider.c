#include "vendor.h"
#include <stdlib.h>

/* Two independent streams deliberately reuse the same object key.
   Only the test barrier posts from a worker. */
struct Stream {
    Notify notify;
    void *context;
    int generation, delayed;
    void (*done)(void *);
};
static struct Stream streams[2];
static unsigned started[2], stopped[2], acknowledged[2], rejected_starts;
static int fail_next, quiet_next;

static void send_event(struct Stream *s, unsigned value) {
    if (!s->notify) abort();
    char text[] = {(char)('A' + (s - streams)), 0};
    struct Notice n = {7, s->generation, value >= 8 ? 2 : 1, value, text, 2};
    s->notify(s->context, &n);
    text[0] = 'X';
}

struct Stream *listen_events(Notify notify, void *context) {
    int lane = streams[0].context != NULL;
    struct Stream *s = &streams[lane];
    if (s->context) abort();
    *s = (struct Stream){notify, context, 1, 0, NULL};
    if (!quiet_next) send_event(s, 1);
    quiet_next = 0;
    if (fail_next) {
        fail_next = 0;
        ++rejected_starts;
        *s = (struct Stream){0};
        return NULL;
    }
    ++started[lane];
    return s;
}

static void acknowledge(struct Stream *s) {
    if (!s->done || s->notify) abort();
    void (*done)(void *) = s->done;
    void *context = s->context;
    ++acknowledged[s - streams];
    *s = (struct Stream){0};
    done(context);
}

void detach_events(struct Stream *s, void (*done)(void *), void *context) {
    if (!s->notify || s->context != context || s->done) abort();
    ++stopped[s - streams];
    send_event(s, 7); /* delivery must already have been revoked */
    s->notify = NULL;
    s->done = done;
    if (!s->delayed) acknowledge(s);
}

int current_object(struct Stream *s, int slot, int generation) {
    if (!s->notify || s->done) abort();
    return slot == 7 && generation == s->generation;
}

/* Positive calls encode lane and value. Control operations arm rejection,
   invalidate A, defer both acknowledgements, or release one stream. */
int command(int action) {
    switch (action) {
    case -1: fail_next = 1; break;
    case -2: ++streams[0].generation; break;
    case -3: streams[0].delayed = streams[1].delayed = 1; break;
    case -4: acknowledge(&streams[0]); break;
    case -5: acknowledge(&streams[1]); break;
    case -6: quiet_next = 1; break;
    case -7: return streams[1].notify != NULL;
    default:
        if (action < 0 || action >= 20) abort();
        send_event(&streams[action / 10], (unsigned)(action % 10));
    }
    return 0;
}

int balance(void) {
    for (int i = 0; i < 2; ++i) {
        if (started[i] != stopped[i] || stopped[i] != acknowledged[i] || streams[i].context) return -1;
    }
    return (int)(acknowledged[0] + acknowledged[1]);
}
