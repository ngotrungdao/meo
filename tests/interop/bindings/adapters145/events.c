#include "events.h"
#include <stdarg.h>
#include <stdlib.h>

/* Synthetic SDL 3-style event stream. Every variant starts with the tag.
   No SDL headers, window, input device or host event queue are needed. */
enum { KEY = 1, MOTION = 2 };
struct Key { int kind; int code; unsigned down : 1; };
struct Motion { int kind; int x; int y; };
union Event {
    struct { int kind; } common;
    struct Key key;
    struct Motion motion;
};

#pragma pack(push, 1)
struct Metadata { unsigned char version; unsigned length; };
#pragma pack(pop)

struct EventQueue {
    struct Metadata info;
    unsigned cursor;
    union Event events[];
};

/* The two counters belong to this single-threaded fixture. */
static int live, releases;
int sample_live(void) { return live; }
int sample_releases(void) { return releases; }

struct EventQueue *sample_open(int capacity) {
    if (capacity != 4) return NULL;
    struct EventQueue *q = malloc(sizeof(*q) + 4 * sizeof(q->events[0]));
    if (!q) return NULL;
    q->info = (struct Metadata){1, 4};
    q->cursor = 0;
    q->events[0].key = (struct Key){KEY, 65, 1};
    q->events[1].motion = (struct Motion){MOTION, -3, 19};
    q->events[2].common.kind = 99;
    q->events[3].key = (struct Key){KEY, -1, 1};
    ++live;
    return q;
}

void sample_close(struct EventQueue *q) {
    if (!q || !live) abort();
    free(q);
    --live;
    ++releases;
}

struct EventSample sample_poll(struct EventQueue *q) {
    if (q->info.version != 1 || q->cursor >= q->info.length)
        return (struct EventSample){0, 0, 0};
    const union Event *event = &q->events[q->cursor++];
    switch (event->common.kind) {
    case KEY:
        if (event->key.code < 0 || event->key.code > 255) break;
        return (struct EventSample){KEY, event->key.code, event->key.down};
    case MOTION:
        return (struct EventSample){MOTION, event->motion.x, event->motion.y};
    }
    /* Unknown tag or malformed payload. Do not forward inactive union bytes. */
    return (struct EventSample){-1, 0, 0};
}

static inline int increment(int x) { return x + 1; }
#define TWICE(x) ((x) * 2)
static int sum(int a, ...) {
    va_list args;
    va_start(args, a);
    int b = va_arg(args, int);
    va_end(args);
    return a + b;
}

#if defined(_WIN32) && defined(__x86_64__)
#define FOREIGN_CC __attribute__((sysv_abi))
#elif defined(__x86_64__)
#define FOREIGN_CC __attribute__((ms_abi))
#elif defined(__aarch64__)
#define FOREIGN_CC __attribute__((preserve_most))
#else
#error Select an alternate test convention for this host
#endif

static FOREIGN_CC __attribute__((noinline)) int adjust(int x) { return x - 2; }

/* The only public entry point here has the ordinary, fixed C signature. */
int sample_fixed(int x) {
    if (x < 0 || x > 100) return -1;
    return adjust(sum(TWICE(increment(x)), 4));
}
