/* Independent ABI client. Link to the same separately compiled provider. */
#include "provider.h"
#include <string.h>

static int less(uint64_t id, int64_t a, int64_t b, _Bool *out) {
    if (!id) return 1;
    *out = a < b;
    return 0;
}
static int shift(uint64_t id, struct Point p, struct Point *out) {
    if (!id) return 1;
    *out = (struct Point){p.y, p.x};
    return 0;
}
static int change(uint64_t id, struct Box b, int64_t n, struct Box *out) {
    if (!n) { *out = b; return 0; }
    if (shift(id, b.origin, &b.origin)) return 1;
    b.slots[2] = b.slots[1] + (int)n;
    b.bytes[47] = 42;
    *out = b;
    return 0;
}
static int filter(uint64_t id, const uint8_t *p, uint64_t n, _Bool *out) {
    *out = n == 4 && !memcmp(p, "\xf0\x9f\x98\xba", 4);
    return 0;
}
static int inspect(uint64_t id, const int64_t *list, uint64_t n, const int64_t *keys, uint64_t k,
                   const int64_t *values, uint64_t v, const int64_t *ids, uint64_t count, int64_t *out) {
    if (n > 1024 || k != v || count > 1024 || k > 1024) return 1;
    if (!n) { *out = 17; return 0; }
    for (uint64_t i = 0; i < count; ++i)
        if (ids[i] == 3)
            for (uint64_t j = 0; j < k; ++j)
                if (keys[j] == ids[i]) { *out = list[0] + values[j]; return 0; }
    return 1;
}
static int read_item(uint64_t id, uint64_t target, int64_t *out) {
    if (id != 9 || target != 10) return 1;
    *out = 42;
    return 0;
}
int main(void) {
    return decide(2, less, 1) != 42 || point(shift, 2) != 42 || moveBox(change, 3) != 42 ||
           acceptLabel(filter, 4) != 42 || sample(0, inspect, 5) != 42 ||
           sample(1, inspect, 6) != 42 || sample(2, inspect, 7) != 42 ||
           sample(9, inspect, 8) != 42 || consult(10, 11, 0, 12, read_item, 9) != 42;
}
