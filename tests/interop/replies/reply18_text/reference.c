#include "provider.c"
#include <stdio.h>
static int compare(uint64_t ticket, const struct meo_utf8_view *v, uint64_t n, int64_t *out) {
    if (ticket != 1) abort();
    if (!n) { *out = 17; return 0; }
    if (n != 4 || v[0].length != 3 || v[1].length || v[2].length != 3 ||
        !v[3].bytes || v[3].length != 2 || memcmp(v[3].bytes, "ok", 2)) return 1;
    if (memcmp(v[0].bytes, "a\0b", 3) || memcmp(v[0].bytes, v[2].bytes, 3)) abort();
    *out = 42;
    return 0;
}
int main(void) {
    for (int i = 0; i < 8; ++i) if (labels(i, compare, 1) != 42) return 1;
    puts("42");
    return opened != closed;
}
