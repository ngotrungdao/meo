#include <stdlib.h>
#include "provider.h"
static int fault, opened, closed;
static int64_t finish(int status, int64_t answer, int64_t expected) {
    if (status && answer != -17) abort();
    ++closed;
    return !status && answer == expected ? 42 : -1;
}
int64_t checkPixels(int (*cb)(uint64_t, const struct Pixel *, uint64_t, int64_t *), uint64_t ticket) {
    ++opened;
    struct Pixel data[] = {{1,65},{2,66},{3,fault == 1 ? 0xd800 : 0x10ffff}};
    int64_t answer = -17;
    int status = cb(ticket, data, 3, &answer);
    return finish(status, answer, 3);
}
int64_t change(uint64_t id, int64_t mode, int (*cb)(uint64_t, uint64_t, int64_t, int64_t *), uint64_t ticket) {
    ++opened;
    int64_t answer = -17;
    int status = cb(ticket, id, fault == 2 ? INT64_MAX : 1, &answer);
    return finish(status, answer, mode ? -1 : 42);
}
int64_t project(const uint64_t *ids, uint64_t count, int64_t mode,
                int (*cb)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t ticket) {
    ++opened;
    int64_t answer = -17;
    if (count != (mode ? 0 : 2)) abort();
    int status = cb(ticket, ids, count, &answer);
    return finish(status, answer, count);
}
