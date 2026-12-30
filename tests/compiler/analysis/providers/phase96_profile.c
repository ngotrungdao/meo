/* Use a separate executable for accounting. Timings never use the ledger. */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <assert.h>
#ifdef LEDGER
static uint64_t copied;
static void *count_copy(void *dst, const void *src, size_t n) {
    copied += n;
    return memcpy(dst, src, n);
}
static void *count_move(void *dst, const void *src, size_t n) {
    copied += n;
    return memmove(dst, src, n);
}
#define memcpy count_copy
#define memmove count_move
#define MEO_ALLOCATION_PROBE_ENTRY probe_entry
#include "../../../memory/allocations/providers/allocation_probe.c"
#undef memcpy
#undef memmove
#else
#define main sample_main
#include "program.c"
#undef main
#endif

#ifdef TRIAL
static void contract(void) {
    TrialBuilder b;
    trial_start(&b);
    assert(trial_reserve(&b, 3) && trial_append(&b, "A\0B", 3));
    TrialBuilder copy = b;
    assert(!trial_discard(&copy) && !trial_append(&copy, "x", 1));
    TrialBorrow view = {&b, b.generation};
#ifdef LEDGER
    fail_at = attempts + 1;
    assert(!trial_append_borrow(&b, view));
    assert(b.length == 3 && b.capacity == 3 && !memcmp(b.data, "A\0B", 3));
    fail_at = 0;
#endif
    assert(trial_append_borrow(&b, view));
    assert(!trial_append_borrow(&b, view));
    assert(!trial_reserve(&b, SIZE_MAX) && !trial_append(&b, "x", SIZE_MAX));
    MeoString result = {0}, work = {0};
    MeoSinkState state = {&result, &work, 0};
    struct meo_string_sink sink = meo_sink_open(&state);
    view.generation = b.generation;
    assert(trial_finish(&b, &sink));
    assert(!trial_finish(&b, &sink) && !trial_discard(&b) && !trial_append_borrow(&b, view));
    assert(result.length == 6 && !memcmp(result.bytes, "A\0BA\0B", 6));
    meo_string_release(&result);
    meo_string_release(&work);
    TrialBuilder abandoned;
    trial_start(&abandoned);
    assert(trial_reserve(&abandoned, 80));
    assert(trial_discard(&abandoned) && !trial_discard(&abandoned));
}
#endif

typedef MeoString (*Operation)(MeoString, int64_t);
static volatile size_t witness;

static void sample(const char *name, Operation op, const char *kind, MeoString piece, int n) {
#ifdef LEDGER
    check_cleanup();
    attempts = peak_live_bytes = copied = 0;
#endif
    MeoString result = op(piece, n);
    assert(result.length == n * piece.length);
    for (int i = 0; i < n; ++i)
        assert(!memcmp(result.bytes + i * piece.length, piece.bytes, piece.length));
    meo_string_release(&result);
    assert(!meo_owners);
#ifdef LEDGER
    check_cleanup();
    printf("data %s %s %u %llu %zu\n", name, kind, attempts, (unsigned long long)copied, peak_live_bytes);
#else
    for (int trial = 0; trial < 5; ++trial) {
        int runs = 1;
        double elapsed;
        do {
            clock_t before = clock();
            for (int i = 0; i < runs; ++i) {
                MeoString out = op(piece, n);
                witness += out.length + (unsigned char)out.bytes[out.length - 1];
                meo_string_release(&out);
            }
            elapsed = (double)(clock() - before) / CLOCKS_PER_SEC;
            if (elapsed >= 0.04) break;
            runs *= 2;
        } while (runs < 16777216);
        printf("time %s %s %.3f\n", name, kind, elapsed * 1e6 / runs);
    }
#endif
}

int main(void) {
#ifdef TRIAL
    contract();
#endif
    Operation operations[] = {meo_f_636f6e636174_2, meo_f_696e746572706f6c617465_2, meo_f_6a6f696e6564_2};
    const char *names[] = {"concat", "template", "join"};
#ifdef TEMPLATE_ONLY
    int first = 1;
    int end = 2;
#elif defined(JOIN_ONLY)
    int first = 2;
#else
    int first = 0;
#endif
#ifndef TEMPLATE_ONLY
    int end = 3;
#endif
    for (int i = first; i < end; ++i) {
        sample(names[i], operations[i], "tiny", meo_string_literal("x"), 3);
        sample(names[i], operations[i], "ascii", meo_string_literal("abcd"), 1024);
        sample(names[i], operations[i], "utf8", meo_string_view("\xc3\xa9\0\xf0\x9f\x99\x82", 7), 1024);
    }
    return 0;
}
