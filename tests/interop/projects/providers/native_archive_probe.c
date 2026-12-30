/* Same-process acquisition/rollback checks for the private archive plan. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static unsigned char nested[8192];
static size_t nested_size;
static size_t live, peak, calls, fail, reads, interrupt, writes;
static void *acquire(size_t n) {
    if (++calls == fail || n > SIZE_MAX - sizeof(size_t))
        return NULL;
    size_t *p = malloc(n + sizeof(*p));
    if (!p)
        abort();
    *p = n;
    live += n;
    if (peak < live)
        peak = live;
    return p + 1;
}
static void *zeroed(size_t n, size_t width) {
    if (!width || n > SIZE_MAX / width)
        abort();
    void *p = acquire(n * width);
    if (p)
        memset(p, 0, n * width);
    return p;
}
static void release(void *p) {
    if (p) {
        size_t *base = (size_t *)p - 1;
        if (*base > live)
            abort();
        live -= *base;
        free(base);
    }
}
#define malloc acquire
#define calloc zeroed
#define free release
#include "native/archive/archive_plan.h"
#undef free
#undef calloc
#undef malloc
#include "archive_test_stage.h"
static size_t fail_write, write_count;
static int fail_readback;

static int capture(void *context, const char *path, size_t expected, size_t budget,
                   unsigned char **data, size_t *length) {
    (void)context;
    if (!expected || expected > budget || !ar_path((const unsigned char *)path, strlen(path)))
        return 0;
    *length = expected;
    *data = zeroed(expected, 1);
    if (*data && nested_size && !strcmp(path, "add.o")) {
        if (nested_size != expected)
            return 0;
        memcpy(*data, nested, expected);
    }
    return *data && ++reads != interrupt;
}

static int verify(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    if (size < 68 || memcmp(data, "!<arch>\n", 8) || ar_extended((ArBytes){data, size}))
        return 0;
    writes = size;
    for (; symbols; symbols = symbols->next)
        symbols->local_definitions = 1;
    return interrupt != 3;
}

static int attempt(ArBytes b, int success) {
    TestArchive file = {.fail_write = fail_write, .fail_readback = fail_readback};
    ArStage stage = {&file, test_append, test_finish, NULL, 0};
    calls = reads = 0;
    int ok = ar_normalize(b, 0, NULL, capture, verify, &stage);
    int result = ok == success && (!success || (stage.view && stage.size && reads == 2));
    if (success)
        write_count = file.calls;
    return result && !live;
}

static size_t seek_count, failed_seek, fetched;
static int virtual_read(void *ctx, uint64_t pos, unsigned char *data, size_t length) {
    uint64_t second = *(const uint64_t *)ctx;
    if (++seek_count == failed_seek)
        return 0;
    fetched += length;
    if (pos == 0 && length == 8)
        memcpy(data, "!<arch>\n", 8);
    else if (pos == 8 && length == 60)
        return ar_write_header(data, "big.o/", (size_t)(second - 68));
    else if (pos == second && length == 60)
        return ar_write_header(data, "end.o/", 8);
    else if (length == 8 && (pos == 68 || pos == second + 60))
        memset(data, 0, length);
    else
        return 0;
    return 1;
}

/* Seed the prior traversal totals to hit each limit with two small
   inputs. Keep this separate from the real allocation high-water mark. */
static int limits(ArBytes b) {
    size_t captured = 0;
    for (int test = 0; test < 5; ++test) {
        ArPlan *plan = calloc(1, sizeof(*plan));
        if (!plan)
            return 0;
        plan->stack[0].input = b;
        plan->stack[0].thin = 1;
        plan->work = AR_MEMBERS - 2 + (test == 2);
        plan->symbols = AR_SYMBOLS - 2 + (test == 3);
        if (test)
            plan->bytes = AR_BYTES - captured + (test == 4);
        size_t depth = 0;
        int ok = ar_walk(plan, NULL, capture, &depth);
        if (!test)
            captured = plan->bytes;
        if (ok && (plan->work != AR_MEMBERS || plan->symbols != AR_SYMBOLS ||
                   (test && plan->bytes != AR_BYTES)))
            abort();
        for (size_t i = 0; i <= depth; ++i)
            release(plan->stack[i].claims);
        for (size_t i = 0; i < plan->files; ++i) {
            release(plan->captures[i].path);
            release(plan->captures[i].owned);
        }
        free(plan);
        if (live || ok != (test < 2))
            return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    unsigned char data[8192];
    if (argc == 3) {
        FILE *inner = fopen(argv[2], "rb");
        if (!inner)
            return 1;
        nested_size = fread(nested, 1, sizeof(nested), inner);
        if (fclose(inner) || !nested_size || nested_size == sizeof(nested))
            return 1;
    }
    FILE *file = (argc == 2 || argc == 3) ? fopen(argv[1], "rb") : NULL;
    if (!file)
        return 1;
    size_t n = fread(data, 1, sizeof(data), file);
    if (fclose(file) || !n || n == sizeof(data))
        return 2;
    ArBytes b = {data, n};
    if (!nested_size && !limits(b))
        return 12;
    peak = 0;
    if (!attempt(b, 1))
        return 3;
    size_t total = calls;
    for (fail = 1; fail <= total; ++fail)
        if (!attempt(b, 0) || calls < fail)
            return 4;
    fail = 0;
    for (interrupt = 1; interrupt <= 3; ++interrupt)
        if (!attempt(b, 0))
            return 5;
    interrupt = 0;
    for (fail_write = 1; fail_write <= write_count; ++fail_write)
        if (!attempt(b, 0))
            return 8;
    fail_write = 0;
    for (fail_readback = 1; fail_readback <= 2; ++fail_readback)
        if (!attempt(b, 0))
            return 9;
    fail_readback = 0;
    uint64_t next, boundary = UINT64_C(1) << 32;
    for (uint64_t pos = boundary - 1; pos <= boundary + 1; ++pos)
        if (!ar_extent(pos + 62, pos, 1, &next) || next != pos + 62 ||
            ar_extent(pos + 61, pos, 1, &next))
            return 6;
    uint64_t second = boundary + 2;
    if (!ar_large_ordinary(&second, second + 68, virtual_read) || fetched != 144)
        return 10;
    printf("PASS simulated %llu byte input, %zu bytes read, %zu seeks\n",
           (unsigned long long)(second + 68), fetched, seek_count);
    for (failed_seek = 1; failed_seek <= 5; ++failed_seek) {
        seek_count = 0;
        if (ar_large_ordinary(&second, second + 68, virtual_read))
            return 11;
    }
    if (ar_extent(UINT64_MAX, UINT64_MAX - 60, 1, &next) ||
        ar_extent(UINT64_MAX, UINT64_MAX - 61, 1, &next) || !attempt(b, 1))
        return 7;
    printf("PASS archive plan: %zu allocation failures, two interrupted captures, "
           "one rejected image, %zu short writes, two readback failures, peak %zu bytes, image %zu bytes, zero live bytes\n",
           total, write_count, peak, writes);
    return 0;
}
