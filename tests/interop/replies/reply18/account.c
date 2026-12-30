#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#ifdef REPLY_LEDGER
#include "ledger.h"
#endif
#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
/* Measure a single successful pass. No timing loop or extra callbacks. */
#ifdef _WIN32
static uint64_t now_ns(void) {
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter)) abort();
    uint64_t n = counter.QuadPart, f = frequency.QuadPart;
    return n/f*1000000000 + n%f*1000000000/f;
}
#else
#include <time.h>
static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec*1000000000 + t.tv_nsec;
}
#endif
static uint64_t began, elapsed;
#define SAMPLE_FAULT
static int bad_scalar;
static uint64_t callback_start, callback_ns, calls;
static int finish_callback(int result) {
    callback_ns += now_ns() - callback_start;
    ++calls;
    return result;
}
#define cb(...) (callback_start = now_ns(), finish_callback(cb(__VA_ARGS__)))
#include "provider.c"
#undef cb
#ifdef REPLY_LEDGER
#include "observe.h"
#endif
static void balanced(void) {
    if (opened != closed || meo_reply_current || live_count || total_allocations != total_frees) abort();
#ifdef REPLY_LEDGER
    check_resources();
#endif
    fprintf(stderr, "callbacks %llu callback_ns %llu\n", (unsigned long long)calls, (unsigned long long)callback_ns);
    fprintf(stderr, "provider_ns %llu\n", (unsigned long long)elapsed);
    fprintf(stderr, "owners %d releases %d pending 0\n", opened, closed);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
#ifdef REPLY_LEDGER
    if (argc == 2 && !strcmp(argv[1], "omit-drop")) {
        omit_drop = 1;
        argv[1] = "count";
    }
#endif
    if (argc == 2 && !strcmp(argv[1], "unicode")) {
        bad_scalar = 1;
        argv[1] = "count";
    }
    return run_program(argc, argv);
}
