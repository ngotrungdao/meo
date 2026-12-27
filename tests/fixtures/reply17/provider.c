#include "provider.h"
#include <stdlib.h>
#include <string.h>
static int opened, released, mixed_calls, point_calls;
#ifdef REPLY_PROBE
static int fault;
#endif
static uint64_t previous, old_ticket;
static int (*old_callback)(uint64_t, uint64_t, int64_t *);
static void start(void) { if (opened++ != released) abort(); }
static int64_t finish(int ok) { ++released; return ok ? 42 : -100; }
int64_t settled(void) { return opened == released && mixed_calls == 1 ? 42 : 0; }

int64_t decide(int64_t x, int (*cb)(uint64_t, int64_t, int64_t, _Bool *), uint64_t ticket) {
    start();
    _Bool r = 0;
    if (cb(ticket, x, x + 1, &r) || !r) return finish(0);
    if (cb(ticket, x + 1, x, &r)) {
        if (!r || cb(ticket, 0, 1, &r) != 1 || !r) abort();
        return finish(x == 13);
    }
    return finish(!r);
}

int64_t mixed(int64_t a, int64_t b, int64_t c, int64_t d,
              int (*cb)(uint64_t, int64_t, _Bool, double, uint32_t, int64_t *), uint64_t ticket) {
    start();
    ++mixed_calls;
    int64_t r = -99;
    uint32_t rune = 0x1f63a;
    int64_t operand = 41;
#ifdef REPLY_PROBE
    if (fault == 1) rune = 0xd800;
    if (fault == 2) operand = INT64_MAX;
#endif
    if (cb(ticket, operand, 1, 1.25, rune, &r)) {
        if (r != -99) abort();
        return finish(0);
    }
    return finish(a == 1 && b == 2 && c == 3 && d == 4 && r == 42);
}

int64_t point(int (*cb)(uint64_t, struct Point, struct Point *), uint64_t ticket) {
    start();
    struct Point p = {7,42}, result = {0};
    if (cb(ticket, p, &result)) return finish(0);
    ++point_calls;
    p.y = 0;
    return finish(result.x == 42 && result.y == 7);
}

int64_t moveBox(int (*cb)(uint64_t, struct Box, int64_t, struct Box *), uint64_t ticket) {
    start();
    struct Box src = {{7,42}, {0,37,0}, {0}}, result = {0};
    if (cb(ticket, src, 0, &result) || result.origin.x != 7 || result.origin.y != 42 ||
        result.slots[1] != 37 || result.slots[2] || result.bytes[47]) return finish(0);
    if (cb(ticket, src, 5, &result)) return finish(0);
    if (point_calls == 2) {
        if (cb(ticket, src, 13, &result) != 1 || result.slots[2] != 42 ||
            result.origin.x != 42 || result.bytes[47] != 42) abort();
        return finish(0);
    }
    return finish(src.slots[2] == 0 && src.bytes[47] == 0 && result.origin.x == 42 &&
                  result.origin.y == 7 && result.bytes[47] == 42 && result.slots[2] == 42);
}

static const uint8_t cat[] = {0xf0,0x9f,0x98,0xba};
int64_t acceptLabel(int (*cb)(uint64_t, const uint8_t *, uint64_t, _Bool *), uint64_t ticket) {
    start();
    _Bool r = 0;
    if (cb(ticket, cat, 4, &r) || !r || cb(ticket, NULL, 0, &r)) return finish(0);
    return finish(!r);
}

int64_t label(int64_t mode, int (*cb)(uint64_t, const uint8_t *, uint64_t, const uint8_t *, uint64_t,
                                      uint8_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    uint8_t bytes[6] = {97,0,98,1,2,3};
    uint64_t n = 55;
    if (!mode) {
        if (cb(ticket, bytes, 3, NULL, 0, bytes + 1, 3, &n)) return finish(0);
        if (n != 3 || memcmp(bytes+1, "a\0b", 3)) abort();
        if (cb(ticket, NULL, 0, NULL, 0, NULL, 0, &n) || n) return finish(0);
        if (cb(ticket, (const uint8_t *)"cat", 3, NULL, 0, bytes, 4, &n)) return finish(0);
        return finish(n == 4 && !memcmp(bytes, cat, 4));
    }
    if (mode == 8 || mode == 9) {
        /* Input and answer share the same 1 MiB budget and native range. */
        static uint8_t block[524289];
        uint64_t size = mode == 8 ? 524288 : 524289;
        block[size-1] = 42;
        int stop = cb(ticket, block, size, NULL, 0, block, size, &n);
        if (block[size-1] != 42) abort();
        return finish(mode == 8 ? !stop && n == size : stop && n == 55);
    }
    if (mode == 10) {
        /* The two output ranges must be disjoint, even for an empty answer. */
        int stop = cb(ticket, NULL, 0, NULL, 0, (uint8_t *)&n, sizeof(n), &n);
        return finish(stop && n == 55);
    }
    const uint8_t invalid[] = {0xed, 0xa0, 0x80, 0};
    int stopped = cb(ticket, mode == 5 ? NULL : mode == 6 ? invalid : cat,
                     mode == 2 ? 3 : mode == 3 ? UINT64_MAX : 4,
                     (const uint8_t *)"stop", mode == 4 ? 4 : 0, bytes, mode == 1 ? 3 : 4, mode == 7 ? NULL : &n);
    if (!stopped || n != 55 || memcmp(bytes, "a\0b\1\2\3", 6) ||
        cb(ticket, NULL, 0, NULL, 0, bytes, 6, &n) != 1 || n != 55) abort();
    return finish(1);
}

int64_t sample(int64_t mode, int (*cb)(uint64_t, const int64_t *, uint64_t,
           const int64_t *, uint64_t, const int64_t *, uint64_t, const int64_t *, uint64_t, int64_t *),
           uint64_t ticket) {
    start();
    int64_t list[1024] = {12}, keys[] = {3,3}, values[] = {30,10}, out = -99;
    if (mode == 10) {
        if (cb(ticket, list, 1, keys, 1, values, 1, keys, 1, list)) return finish(0);
        return finish(list[0] == 42 && keys[0] == 3 && values[0] == 30);
    }
    if (mode == 9) {
        int64_t all[1024], entries[1024];
        for (int i = 0; i < 1024; ++i) {
            all[i] = i;
            entries[i] = 30;
        }
        if (cb(ticket, list, 1, all, 1024, entries, 1024, all, 1024, &out)) return finish(0);
        entries[3] = 0;
        return finish(out == 42);
    }
    uint64_t n = mode == 0 ? 1024 : mode == 1 ? 0 : mode == 2 ? 1025 : 1;
    uint64_t count = mode == 3 ? 2 : mode == 6 ? 1025 : mode == 1 ? 0 : 1;
    int stopped = cb(ticket, mode == 8 ? NULL : list, n, keys, count, values, mode == 4 ? 0 : count,
                     keys, mode == 5 ? 2 : mode == 7 ? UINT64_MAX : mode == 1 ? 0 : 1, &out);
    if (stopped && out != -99) abort();
    list[0] = 0;
    return finish(mode >= 2 ? stopped : !stopped && out == (mode ? 17 : 42));
}

int64_t consult(uint64_t id, uint64_t other, int64_t mode, uint64_t alias,
                int (*cb)(uint64_t, uint64_t, int64_t *), uint64_t ticket) {
    start();
    int64_t out = -99;
    if (mode == 13) abort();
    if (!alias || alias == id || alias == ticket || alias == other) abort();
    if (!id || !other || id == ticket || other == id || id == previous) abort();
    if (old_callback && (old_callback(old_ticket, previous, &out) != 1 || out != -99)) abort();
    uint64_t input = mode == 1 ? other : mode == 2 ? previous : mode == 3 ? 0 : id;
    previous = id;
    old_ticket = ticket;
    old_callback = cb;
#ifdef REPLY_PROBE
    if (mode == 0) probe_foreign(cb, ticket, id);
#endif
    if (mode == 5) {
        if (cb(ticket, id, NULL) != 1 || cb(ticket, id, &out) != 1 || out != -99) abort();
        return finish(1);
    }
    if (mode == 6) {
        if (cb(ticket, alias, &out) || out != 42) return finish(0);
        out = -99;
    }
    int stop = cb(ticket, input, &out);
    if (stop && out != -99) abort();
    return finish(mode >= 1 && mode <= 3 ? stop : !stop && out == (mode == 4 ? -1 : 42));
}
