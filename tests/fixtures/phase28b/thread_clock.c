/* Linux timing control only. Keep every poll and the existing tick threshold.
   Substitute the calling thread's CPU time in this isolated translation unit. */
#define _GNU_SOURCE
#include <stdlib.h>
#include <time.h>

static clock_t thread_clock(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts)) abort();
    return ts.tv_sec * CLOCKS_PER_SEC + ts.tv_nsec * (long long)CLOCKS_PER_SEC / 1000000000;
}

#define clock thread_clock
#include "program.c"
