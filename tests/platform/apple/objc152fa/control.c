/* Fixed-width C control only. No Apple SDK declarations or runtime. */
#include "types.h"
#include <stdbool.h>
#include <stdlib.h>

typedef struct { volatile int64_t value; } *MEOProbeHandle;
static int created, destroyed, fail_next;

static void ref_release(MEOProbeHandle b) {
    if (b) {
        ++destroyed;
        free(b);
    }
}
static MEOProbeHandle ref_create(int64_t v) {
    if (fail_next == 2) {
        fail_next = 0;
        return NULL;
    }
    MEOProbeHandle b = malloc(sizeof(*b));
    if (b) {
        ++created;
        if (fail_next) {
            fail_next = 0;
            ref_release(b);
            return NULL;
        }
        b->value = v;
    }
    return b;
}
static int ref_constant(void) { return 21; }
static __attribute__((noinline)) int64_t ref_get(MEOProbeHandle b) { return b->value; }
static void ref_set(MEOProbeHandle b, int64_t v) { b->value = v; }
static long long ref_sum(MEOProbeHandle b, int x, long long y) { (void)b; return x + y; }
static bool ref_flag(MEOProbeHandle b, int64_t n) { return b->value == n; }
static double ref_scale(MEOProbeHandle b, float x, double y) { (void)b; return x * y; }
static int ref_byte(MEOProbeHandle b, const unsigned char *p) { (void)b; return p ? *p : -1; }
static MEOProbeHandle ref_maybe(MEOProbeHandle b, bool present) { return present ? b : NULL; }
static MEOProbeHandle ref_copy(MEOProbeHandle b) { return ref_create(b->value); }
static int64_t ref_nil(MEOProbeHandle b) { return b ? b->value : 0; }
static int ref_missing(MEOProbeHandle b) { (void)b; return 0; }
static int ref_throwing(MEOProbeHandle b) { (void)b; return -4; }
static MEOPoint ref_pair(MEOProbeHandle b) { (void)b; return (MEOPoint){7, 1.5}; }
static MEORange ref_large(MEOProbeHandle b) { (void)b; return (MEORange){3, 5, 8}; }

#include "runner.h"
