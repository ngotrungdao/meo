#include "provider.h"
#include <stdlib.h>
#include <string.h>

static int opened, closed;
static char *source;
static void forget(void) {
    if (!source) abort();
    memset(source, '!', 3);
    free(source);
    source = NULL;
}
int64_t labels(int64_t mode, int (*cb)(uint64_t, const struct meo_utf8_view *, uint64_t, int64_t *),
               uint64_t ticket) {
    if (source || !(source = malloc(3))) abort();
    ++opened;
    memcpy(source, "a\0b", 3);
    struct meo_utf8_view views[] = {{source,3}, {NULL,0}, {source,3}, {"ok",2}, {NULL,0}, {NULL,0}};
    uint64_t n = 4;
    if (mode == 1) n = 3;                   /* incomplete row */
    if (mode == 2) views[3].bytes = "\xc0\x80";
    if (mode == 3) views[3].bytes = NULL;
    if (mode == 4) views[3].length = 3;     /* one byte over */
    if (mode == 5) n = 6;
    if (mode == 6) n = UINT64_MAX;
    if (mode == 7) n = 0;
    int64_t answer = -7;
    int status = cb(ticket, n ? views : NULL, n, &answer);
    if (source) forget();
    ++closed;
    if (status && answer != -7) abort();
    if (mode == 0 || mode == 7) return !status && answer == (mode ? 17 : 42) ? 42 : -1;
    return status == 1 ? 42 : -1;
}
