/* Supplementary timings with the original provider and inputs. */
#include <assert.h>
#include "workload.h"
static int exercise(void) {
    MEOProbeHandle p = ref_create(21);
    assert(p && measure_get(p) == 21 && ref_constant() == 21);
    ref_set(p, 41);
    assert(ref_sum(p, -1, 43) == 42 && ref_flag(p, 41) && !ref_flag(p, -1));
    const unsigned char byte = 255;
    uint64_t t = now_ns();
    assert(ref_scale(p, 1.625f, 2.0) == 3.25);
    assert(ref_byte(p, &byte) == 255 && ref_byte(p, NULL) == -1);
    assert(ref_maybe(p, 1) == p && !ref_maybe(p, 0));
    printf("conversions_ns=%llu\n", (unsigned long long)(now_ns() - t));
    t = now_ns();
    MEOProbeHandle q = ref_copy(p);
    assert(q && q != p);
    printf("copy_ns=%llu\n", (unsigned long long)(now_ns() - t));
    ref_set(p, 99);
    ref_release(p);
    assert(ref_get(q) == 41);
    ref_release(q);
    assert(created == 2 && destroyed == 2);
    return 0;
}
