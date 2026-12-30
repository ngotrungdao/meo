/* No generated headers or Meo runtime. Independently check provider
   argument order, layouts, answer storage and status handling. */
#include <stdio.h>
#include <string.h>
#include "provider.c"

static int fill(uint64_t t, int64_t mode, int64_t *dst, uint64_t n, uint64_t *written) {
    if (t != 1 || mode == 2 || n < 2) return 1;
    dst[0] = 40;
    dst[1] = 2;
    *written = 2;
    return 0;
}
static int map(uint64_t t, int64_t x, int64_t *keys, uint64_t n, int64_t *dst, uint64_t m, uint64_t *written) {
    if (t != 1 || n < 2 || m < 2) return 1;
    keys[0] = dst[1] = x;
    keys[1] = dst[0] = 2;
    *written = 2;
    return 0;
}
static int selected(uint64_t t, uint64_t id, uint64_t *dst, uint64_t n, uint64_t *written) {
    if (t != 1 || !n) return 1;
    *dst = id;
    *written = 1;
    return 0;
}
static int check(uint64_t ticket, const int8_t *a0, uint64_t n0,
                  const int16_t *a1, uint64_t n1,
                  const int32_t *a2, uint64_t n2,
                  const int64_t *a3, uint64_t n3,
                  const uint8_t *a4, uint64_t n4,
                  const uint16_t *a5, uint64_t n5,
                  const uint32_t *a6, uint64_t n6,
                  const uint64_t *a7, uint64_t n7,
                  const _Bool *a8, uint64_t n8,
                  const float *a9, uint64_t n9,
                  const double *a10, uint64_t n10,
                  const uint32_t *a11, uint64_t n11, int64_t *out) {
    if (ticket != 1 || n0 != 1 || a0[0] != INT8_MIN ||
        n1 != 1 || a1[0] != INT16_MIN ||
        n2 != 1 || a2[0] != INT32_MIN ||
        n3 != 1 || a3[0] != INT64_MIN ||
        n4 != 1 || a4[0] != UINT8_MAX ||
        n5 != 1 || a5[0] != UINT16_MAX ||
        n6 != 1 || a6[0] != UINT32_MAX ||
        n7 != 1 || a7[0] != UINT64_MAX ||
        n8 != 1 || a8[0] != 1 ||
        n9 != 2 || !signbit(a9[0]) || !isinf(a9[1]) || n10 != 2 || !isnan(a10[0]) ||
        !isinf(a10[1]) || n11 != 2 || a11[1] != 0x10ffff) return 1;
    *out = 42;
    return 0;
}
static int rect(uint64_t t, const struct Rect *v, uint64_t n, int64_t *out) {
    if (t != 1 || n != 2) return 1;
    *out = v[0].point.x + v[0].size[1];
    return 0;
}
static int digits(uint64_t t, int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t *out) {
    *out = (((a*10 + b)*10 + c)*10 + d)*10 + e;
    return t != 1;
}
static int paint(uint64_t t, struct Tile in, struct Tile *out) {
    in.bytes[8191] = 42;
    *out = in;
    return t != 1;
}
static int ragged(uint64_t t, const int64_t *a, uint64_t n, const uint64_t *sizes, uint64_t m, int64_t *out) {
    if (t != 1 || n != 3 || m != 3 || sizes[0] != 2 || sizes[1] || sizes[2] != 1) return 1;
    *out = a[1]+a[2];
    return 0;
}
static int sum(uint64_t t, const struct Point *rows, uint64_t n, int64_t *out) {
    if (t != 1 || n != 2) return 1;
    *out = rows[0].x + rows[0].y;
    return 0;
}
static int match(uint64_t t, const struct meo_utf8_view *v, uint64_t n, int64_t *out) {
    if (t != 1 || n != 3 || v[0].length != 3 || v[1].length || v[2].length != 3 ||
        memcmp(v[0].bytes, v[2].bytes, 3)) return 1;
    *out = 42;
    return 0;
}
static int copy(uint64_t t, const uint8_t *s, uint64_t n, uint8_t *dst, uint64_t cap, uint64_t *written) {
    if (t != 1 || n > cap || n > 1048577 || (n && s[n-1] == 0xff)) return 1;
    memmove(dst, s, n);
    *written = n;
    return 0;
}
static int lookup(uint64_t t, const uint8_t *list, uint64_t n, const int64_t *keys, uint64_t k,
                  const _Bool *flags, uint64_t f, const uint32_t *ids, uint64_t m, int64_t *out) {
    if (t != 1 || n != 1025 || k != 1 || k != f || m != 2 || list[0] ||
        keys[0] != 7 || !flags[0] || ids[0] != 3) return 1;
    *out = 42;
    return 0;
}
static int observe(uint64_t t, const uint64_t *ids, uint64_t n, int64_t *out) {
    if (t != 1 || n != 3 || ids[0] != ids[1] || ids[0] == ids[2]) return 1;
    *out = 42;
    return 0;
}
static int update(uint64_t t, uint64_t id, int64_t delta, int64_t *out) {
    if (t != 1 || id != 42 || delta != 1) return 1;
    *out = 42 + delta;
    return 0;
}
int main(void) {
    uint64_t ids[] = {1,2,3,4};
    if (rotate(1,2,3,4,5,digits,1) != 42 || draw(paint,1) != 42 || points(sum,1) != 42 ||
        people(ids,2,0,observe,1) != 42 || children(ids+2,2,0,observe,1) != 42 ||
        adjust(42,0,update,1) != 42) return 1;
    for (int i = 0; i < 4; i++) {
        if (i < 3 && rows(i, ragged, 1) != 42) return 5;
        if (table(i,lookup,1) != 42) return 2;
        if (i < 2 && (lines(i,match,1) != 42 || large(i,copy,1) != 42)) return 3;
    }
    if (samples(check,1) != 42) return 10;
    if (unique(fill,1) != 42 || pairs(map,1) != 42 || selectPerson(7,selected,1) != 42) return 6;
    for (int i = 0; i < 3; ++i) if (output(i,fill,1) != 42) return 7;
    if (rectangles(rect,1) != 42) return 8;
    for (int i = 0; i < 3; ++i) if (chunks(i,copy,1) != 42) return 9;
    if (opened != closed) return 4;
    puts("42");
    return 0;
}
