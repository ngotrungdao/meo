/* Private, executable-only integer notification bridge. The only runtime
   token is the opaque registration provided by NativeCallback. */
#pragma once
#include "owners.h"
#include <stdatomic.h>

#ifdef __OBJC__
#include <Block.h>
#endif

static _Thread_local int mb_entered;
typedef int (*MbPost)(void *, int64_t);
typedef void (*MbDone)(void *);
typedef struct {
    MbPost post;
    MbDone done;
    void *context;
    void *provider;
    atomic_int state;
    int armed;
} MbChannel;

enum { MB_MANY, MB_ONCE, MB_CLOSED };

static inline int mb_deliver(MbChannel *ch, int64_t value) {
    int mode = atomic_load(&ch->state);
    if (mode == MB_CLOSED) return 2;
    if (mode == MB_ONCE && !atomic_compare_exchange_strong(&ch->state, &mode, MB_CLOSED))
        return 2;
    /* A concurrent stop cannot retire the context while this copy is live.
       The runtime also checks revocation under its own queue lock. */
    return ch->post(ch->context, value);
}

static inline void mb_last_use(MbChannel *ch) {
    MB_EVENT(capture_close);
    if (ch->armed) {
        MB_EVENT(ack);
        ch->done(ch->context);
    }
}

#ifdef __OBJC__
#define MB_STATE(sink) (&(sink)->channel)
#define MB_DROP_SINK(sink) [(sink) release]
#else
typedef struct { MbChannel channel; atomic_int refs; } MbSink;
#define MB_STATE(sink) (&(sink)->channel)
static inline MbSink *mb_new_sink(void) {
    MbSink *s = calloc(1, sizeof *s);
    if (s) atomic_init(&s->refs, 1);
    return s;
}
static inline MbSink *mb_keep_sink(MbSink *s) {
    atomic_fetch_add(&s->refs, 1);
    return s;
}
static inline void mb_drop_sink(MbSink *s) {
    if (atomic_fetch_sub(&s->refs, 1) == 1) {
        mb_last_use(MB_STATE(s));
        free(s);
    }
}
#define MB_DROP_SINK(sink) mb_drop_sink(sink)
#endif
