#include "workload.h"

static void layout(void) {
#ifdef __OBJC__
    printf("BOOL=%zu\nNSInteger=%zu\nNSUInteger=%zu\n", sizeof(BOOL),
           sizeof(NSInteger), sizeof(NSUInteger));
#else
    printf("BOOL=%zu\nNSInteger=%zu\nNSUInteger=%zu\n", sizeof(bool),
           sizeof(int64_t), sizeof(uint64_t));
#endif
    printf("int=%zu\npointer=%zu\nfloat=%zu\ndouble=%zu\n",
           sizeof(int), sizeof(void *), sizeof(float), sizeof(double));
    printf("layout.point=%zu,%zu,%zu,%zu\n", sizeof(MEOPoint), _Alignof(MEOPoint),
           offsetof(MEOPoint, code), offsetof(MEOPoint, weight));
    printf("layout.range=%zu,%zu,%zu,%zu,%zu\n", sizeof(MEORange), _Alignof(MEORange),
           offsetof(MEORange, x), offsetof(MEORange, y), offsetof(MEORange, z));
}

static int exercise(void) {
    MEOProbeHandle b = ref_create(21);
    if (!b)
        return 1;
    long long first = measure_get(b);
    printf("create=1\nconstant=%d\nget=%lld\n", ref_constant(), first);
    ref_set(b, 41);
    printf("set=%lld\n", (long long)ref_get(b));
    printf("sum=%lld\n", ref_sum(b, -1, 43));
    printf("flag=%d,%d\n", (int)ref_flag(b, 41), (int)ref_flag(b, -1));
    printf("scale=%.17g\n", ref_scale(b, 1.625f, 2.0));
    const unsigned char bytes[] = {255};
    printf("byte=%d,%d\n", ref_byte(b, bytes), ref_byte(b, NULL));
    printf("maybe=%d,%d\n", ref_maybe(b, 1) == b, ref_maybe(b, 0) == NULL);
    printf("nil=%lld\nmissing=%d\nthrowing=%d\n", (long long)ref_nil(NULL),
           ref_missing(b), ref_throwing(b));
    MEOPoint point = ref_pair(b);
    MEORange range = ref_large(b);
    printf("pair=%d,%.17g\nlarge=%lld,%lld,%lld\n", point.code, point.weight,
           (long long)range.x, (long long)range.y, (long long)range.z);
    MEOProbeHandle copy = ref_copy(b);
    if (!copy) {
        ref_release(b);
        return 2;
    }
    ref_set(b, 99);
    int distinct = copy != b;
    ref_release(b);
    printf("copy=%lld\n", (long long)ref_get(copy));
    ref_release(copy);
    printf("release=%d,%d\n", created, destroyed);

    fail_next = 2;
    MEOProbeHandle failed = ref_create(0);
    printf("null_factory=%d\n", failed != NULL);
    if (failed)
        ref_release(failed);
    MEOProbeHandle retry = ref_create(7);
    if (!retry)
        return 3;
    fail_next = 1;
    failed = ref_copy(retry);
    printf("failed_copy=%d\n", !failed && ref_get(retry) == 7);
    if (failed)
        ref_release(failed);
    ref_release(retry);
    printf("balanced=%d,%d\n", created, destroyed);
    layout();
#ifdef __OBJC__
    printf("foundation=%llu\n", (unsigned long long)ref_foundation(@"A\U0001F600"));
    encodings();
#endif
    return !distinct || created != destroyed;
}
