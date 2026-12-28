#include "provider.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int opened, closed;
static void start(void) {
    if (opened++ != closed) abort();
#ifdef SAMPLE_FAULT
    began = now_ns();
#endif
}
static int64_t end_call(int ok) {
#ifdef SAMPLE_FAULT
    elapsed += now_ns() - began;
#endif
    ++closed;
    return ok ? 42 : -1;
}
int64_t output(int64_t mode, int (*cb)(uint64_t, int64_t, int64_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    uint64_t n = 99;
    int64_t values[] = {-7,-8};
    int status = mode == 4 ? cb(ticket, mode, values, UINT64_MAX, &n) :
                 mode == 5 ? cb(ticket, mode, values, 2, (uint64_t *)&values[0]) :
                 cb(ticket, mode, values, mode == 1 ? 1 : 2, &n);
    if (status && (n != 99 || values[0] != -7 || values[1] != -8)) abort();
    return end_call(mode ? status == 1 : !status && n == 2 && values[0] == 40 && values[1] == 2);
}
int64_t pairs(int (*cb)(uint64_t, int64_t, int64_t *, uint64_t, int64_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    uint64_t n = 99;
    int64_t keys[] = {-7,-8}, values[] = {-9,-10};
    int status = cb(ticket, 40, keys, 2, values, 2, &n);
    if (status && (n != 99 || keys[0] != -7 || values[1] != -10)) abort();
    return end_call(!status && n == 2 && keys[0] == 40 && keys[1] == 2 && values[0] == 2 && values[1] == 40);
}
int64_t unique(int (*cb)(uint64_t, int64_t, int64_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    uint64_t n = 99;
    int64_t values[] = {-7,-8};
    int status = cb(ticket, 40, values, 2, &n);
    return end_call(!status && n == 2 && values[0] == 40 && values[1] == 2);
}
int64_t selectPerson(uint64_t id, int (*cb)(uint64_t, uint64_t, uint64_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    uint64_t n = 99, selected = 0;
    int status = cb(ticket, id, &selected, 1, &n);
    return end_call(!status && n == 1 && selected == id);
}
int64_t adjust(uint64_t id, int64_t mode, int (*cb)(uint64_t, uint64_t, int64_t, int64_t *), uint64_t ticket) {
    start();
    int64_t out = -7;
    int status = cb(ticket, id, mode ? 13 : 1, &out);
    if (status && out != -7) abort();
    return end_call(!status && out == 43);
}
int64_t people(const uint64_t *ids, uint64_t count, int64_t mode,
               int (*cb)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t ticket) {
    static uint64_t old;
    int64_t out = -7;
    start();
    if (mode == 2) return end_call(!count && !cb(ticket, NULL, 0, &out) && out == 0);
    if (count != 2 || !ids || ids[0] == ids[1] || old == ids[0]) abort();
    if (mode) return end_call(cb(ticket, &old, 1, &out) == 1 && out == -7);
    old = ids[0];
    uint64_t repeated[] = {ids[0], ids[0], ids[1]};
    return end_call(!cb(ticket, repeated, 3, &out) && out == 42);
}
int64_t children(const uint64_t *ids, uint64_t count, int64_t mode,
                 int (*cb)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t ticket) {
    return people(ids, count, mode, cb, ticket);
}
int64_t rectangles(int (*cb)(uint64_t, const struct Rect *, uint64_t, int64_t *), uint64_t ticket) {
    start();
    struct Rect data[] = {{{40,1},{1,2}},{{10,20},{3,4}}};
    int64_t out = 0;
    int status = cb(ticket, data, 2, &out);
    return end_call(!status && out == 42 && data[0].size[1] == 2);
}
/* An adapter owns the complete transaction. Split a byte stream only at
   scalar boundaries. No part of the application sink changes before EOF. */
int64_t chunks(int64_t mode, int (*cb)(uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *),
               uint64_t ticket) {
    start();
    uint8_t src[] = {'a',0,0xe2,0x82,0xac,'b'}, published[6] = {77}, staging[6] = {0};
    if (mode == 1) src[5] = 0xff;
    size_t used = 0;
    for (size_t i = 0; i < sizeof(src); ) {
        size_t end = i + 4;
        if (end >= sizeof(src)) end = sizeof(src);
        else while (end > i && (src[end] & 0xc0) == 0x80) --end;
        uint64_t n = 99;
        if (end == i || cb(ticket, src+i, end-i, staging+used, sizeof(staging)-used, &n))
            return end_call(mode == 1 && used == 2 && n == 99 && published[0] == 77);
        if (n != end-i) return end_call(0);
        used += n;
        if (mode == 2) return end_call(published[0] == 77);
        i = end;
    }
    memcpy(published, staging, used);
    return end_call(!mode && used == sizeof(src) && !memcmp(src, published, used));
}
int64_t rotate(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e,
               int (*cb)(uint64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t *), uint64_t ticket) {
    start();
    int64_t out = 0;
    return end_call(!cb(ticket, e,d,c,b,a, &out) && out == 54321);
}
int64_t draw(int (*cb)(uint64_t, struct Tile, struct Tile *), uint64_t ticket) {
    start();
    struct Tile original = {{7}}, result = {{0}};
    return end_call(!cb(ticket, original, &result) && result.bytes[0] == 7 &&
                    result.bytes[8191] == 42 && original.bytes[8191] == 0);
}
int64_t samples(int (*cb)(uint64_t,
                      const int8_t *, uint64_t,
                      const int16_t *, uint64_t,
                      const int32_t *, uint64_t,
                      const int64_t *, uint64_t,
                      const uint8_t *, uint64_t,
                      const uint16_t *, uint64_t,
                      const uint32_t *, uint64_t,
                      const uint64_t *, uint64_t,
                      const _Bool *, uint64_t,
                      const float *, uint64_t,
                      const double *, uint64_t,
                      const uint32_t *, uint64_t,
                      int64_t *), uint64_t ticket) {
    start();
    int8_t sample0[] = {INT8_MIN};
    int16_t sample1[] = {INT16_MIN};
    int32_t sample2[] = {INT32_MIN};
    int64_t sample3[] = {INT64_MIN};
    uint8_t sample4[] = {UINT8_MAX};
    uint16_t sample5[] = {UINT16_MAX};
    uint32_t sample6[] = {UINT32_MAX};
    uint64_t sample7[] = {UINT64_MAX};
    _Bool sample8[] = {1};
    float sample9[] = {-0.0f,INFINITY};
    double sample10[] = {NAN,INFINITY};
    uint32_t sample11[] = {0,0x10ffff};
#ifdef SAMPLE_FAULT
    if (bad_scalar) sample11[1] = 0xd800;
#endif
    int64_t answer = -7;
    int status = cb(ticket, sample0, 1,
                    sample1, 1,
                    sample2, 1,
                    sample3, 1,
                    sample4, 1,
                    sample5, 1,
                    sample6, 1,
                    sample7, 1,
                    sample8, 1,
                    sample9, 2,
                    sample10, 2,
                    sample11, 2, &answer);
    if (status && answer != -7) abort();
    return end_call(!status && answer == 42);
}
int64_t rows(int64_t mode, int (*cb)(uint64_t, const int64_t *, uint64_t, const uint64_t *, uint64_t, int64_t *),
             uint64_t ticket) {
    start();
    int64_t values[] = {1, 40, 2}, out = -7;
    uint64_t sizes[] = {2, 0, mode == 1 ? UINT64_MAX : mode == 2 ? 0 : 1};
    int status = cb(ticket, values, 3, sizes, 3, &out);
    return end_call(mode ? status == 1 && out == -7 : !status && out == 42);
}
int64_t points(int (*cb)(uint64_t, const struct Point *, uint64_t, int64_t *), uint64_t ticket) {
    start();
    struct Point p[] = {{40,2},{10,20}};
    int64_t out = 0;
    if (cb(ticket, p, 2, &out)) return end_call(0);
    p[0].x = 0;
    return end_call(out == 42);
}
int64_t lines(int64_t mode, int (*cb)(uint64_t, const struct meo_utf8_view *, uint64_t, int64_t *), uint64_t ticket) {
    start();
    struct meo_utf8_view views[] = {{"a\0b",3},{NULL,0},{"a\0b",3}};
    if (mode) views[2].bytes = "\xed\xa0\x80";
    int64_t out = -7;
    int status = cb(ticket, views, 3, &out);
    return end_call(mode ? status == 1 && out == -7 : !status && out == 42);
}
int64_t large(int64_t mode, int (*cb)(uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *), uint64_t ticket) {
    start();
    static uint8_t text[1048578];
    uint64_t written = 99;
    uint64_t n = mode ? sizeof(text) : sizeof(text)-1;
    text[n-1] = 42;
    int status = cb(ticket, text, n, text, n, &written);
    return end_call(mode ? status == 1 && written == 99 : !status && written == n && text[n-1] == 42);
}
int64_t table(int64_t mode, int (*cb)(uint64_t, const uint8_t *, uint64_t, const int64_t *, uint64_t,
                                    const _Bool *, uint64_t, const uint32_t *, uint64_t, int64_t *), uint64_t ticket) {
    start();
    uint8_t list[1026] = {0};
    int64_t keys[] = {7,7}, out = -7;
    _Bool values[] = {1,0};
    uint32_t ids[] = {3,4};
    uint64_t n = mode == 1 ? 1026 : mode == 2 ? UINT64_MAX : 1025;
    uint64_t k = mode == 3 ? 2 : 1;
    int status = cb(ticket, list, n, keys, k, values, k, ids, 2, &out);
    return end_call(mode ? status == 1 && out == -7 : !status && out == 42);
}
