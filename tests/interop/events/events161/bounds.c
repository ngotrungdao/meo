/* Emulate the one-ticket consumer. The separate barriers probe uses the
   real runtime and a worker. Fill each boundary once and wrap once. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int deny, calls;
static void *reserve(size_t n, size_t bytes) {
    ++calls;
    if (!deny) return calloc(n, bytes);
    if (deny == 1) deny = 0;
    return NULL;
}

#define calloc reserve
#include "bindings.c"
#undef calloc
#include <provider.c>
#define EV_(name) meo_events_listen_events_##name
static int64_t pending;
static unsigned acks, wakes;
static int post(void *data, int64_t ticket) {
    assert(data && !pending && ticket > 0);
    ++wakes;
    pending = ticket;
    return 0;
}
static void done(void *data) { assert(data); ++acks; }
static void take(int64_t expected, int length, int first) {
    assert(pending && EV_(pending)() == 1);
    int64_t stale = pending - 1, ticket = pending, a, b, c, d, e;
    assert(!EV_(take)(stale, &a, &b, &c, &d, &e));
    pending = 0;
    int64_t turn = EV_(take)(ticket, &a, &b, &c, &d, &e);
    assert(turn && d == expected && e == length);
    assert(EV_(byte)(turn, 0) == first);
    EV_(finish)(turn);
    assert(EV_(byte)(turn, 0) == -1);
}
int main(void) {
    int owner;
    for (int mode = 1; mode <= 2; ++mode) {
        deny = mode;
        assert(!EV_(start)(post, &owner, done));
        assert(!atomic_load(&EV_(reserved)) && !starts && !acks && calls == mode);
    }
    deny = 0;
    EV_(channel) *ch = EV_(start)(post, &owner, done);
    assert(ch && atomic_load(&EV_(reserved)) == sizeof *ch);
    assert(!EV_(start)(post, &owner, done) && starts == 1);
    const unsigned char malformed[][8] = {
        {0xc0, 0x80}, {0xed, 0xa0, 0x80}, {0xf4, 0x90, 0x80, 0x80}, {0xe1, 0x80}, {0x80}
    };
    int lengths[] = {2, 3, 4, 2, 1};
    struct Notice n = {7, 1, 1, 42, NULL, 0, NULL};
    source.notify(ch, &n);
    take(42, 0, -1);
    for (int i = 0; i < 5; ++i) {
        n.raw = malformed[i];
        n.text = (const char *)n.raw;
        n.length = lengths[i];
        source.notify(ch, &n);
        if (RAW_BYTES) take(42, n.length, malformed[i][0]);
        else assert(!pending && EV_(overflow)() == 4);
    }
    unsigned char data[8] = {0xf4, 0x8f, 0xbf, 0xbf, 0, 1, 2, 3};
    n.raw = data;
    n.text = (const char *)data;
    n.length = 8;
    for (unsigned i = 0; i < LIMIT; ++i) {
        n.value = i;
        source.notify(ch, &n);
    }
    data[0] = 0;
    command(3);
    assert(EV_(overflow)() & 1);
    int64_t first = pending;
    for (int i = 0; i < LIMIT; ++i) take(i, 8, 244);
    command(10);
    command(11); /* merge even on a full one-slot channel */
    take(11, 4, 65);
    assert(!pending && !EV_(pending)());
    EV_(stop)(ch);
    ch = EV_(start)(post, &owner, done);
    command(5);
    int64_t x;
    assert(!EV_(take)(first, &x, &x, &x, &x, &x));
    take(5, 4, 65);
    EV_(stop)(ch);
    assert(calls == 4 && acks == 2 && !atomic_load(&EV_(reserved)) && balance() == 2);
    printf("%u %zu %u\n", LIMIT, sizeof *ch, wakes);
}
