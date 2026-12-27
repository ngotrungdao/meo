/* Measure the existing C ABI against the public library, without test hooks. */
#include "types.h"
#include "badge.h"

typedef void *MEOProbeHandle;
#define ref_get badge_query
#include "workload.h"

static int exercise(void) {
    if (badge_start())
        return 1;
    MEOProbeHandle b = badge_create("Meo");
    if (!b)
        return 2;
    int status = badge_notify(badge_ticket(b), 21);
    if (!status)
        printf("get=%lld\n", measure_get(b));
    badge_close(b);
    return status || badge_status();
}
