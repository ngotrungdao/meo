/* Linux only. Attribute elapsed time in a separate diagnostic build.
   A thread owns its row until the program joins all workers. */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <ucontext.h>

enum { LOCK, UNLOCK, WAKE, CPU_CLOCK, SWITCH, KINDS };
typedef struct {
    uint64_t calls[KINDS], ns[KINDS];
} __attribute__((aligned(128))) Trace;
static Trace rows[5];
static unsigned used;
static _Thread_local Trace *row;

static uint64_t stamp(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return t.tv_sec * UINT64_C(1000000000) + t.tv_nsec;
}
static void record(int kind, uint64_t start) {
    uint64_t end = stamp();
    if (!row) {
        unsigned i = __atomic_fetch_add(&used, 1, __ATOMIC_RELAXED);
        if (i >= sizeof rows / sizeof *rows) abort();
        row = &rows[i];
    }
    ++row->calls[kind];
    row->ns[kind] += end - start;
}
static int lock_cost(pthread_mutex_t *mutex) {
    uint64_t start = stamp();
    int rc = pthread_mutex_lock(mutex);
    record(LOCK, start);
    return rc;
}
static int unlock_cost(pthread_mutex_t *mutex) {
    uint64_t start = stamp();
    int rc = pthread_mutex_unlock(mutex);
    record(UNLOCK, start);
    return rc;
}
static int wake_cost(pthread_cond_t *cond) {
    uint64_t start = stamp();
    int rc = pthread_cond_broadcast(cond);
    record(WAKE, start);
    return rc;
}
static clock_t clock_cost(void) {
    uint64_t start = stamp();
    clock_t result = clock();
    record(CPU_CLOCK, start);
    return result;
}
static int switch_count(ucontext_t *from, const ucontext_t *to) {
    /* A context switch returns after running other work. Only count it. */
    record(SWITCH, stamp());
    return swapcontext(from, to);
}

#define pthread_mutex_lock lock_cost
#define pthread_mutex_unlock unlock_cost
#define pthread_cond_broadcast wake_cost
#define clock clock_cost
#define swapcontext switch_count
#define main compute_main
#include "program.c"
#undef main

int main(int argc, char **argv) {
    int status = compute_main(argc, argv);
    for (unsigned i = 0; i < used; ++i) {
        fprintf(stderr, "thread %u", i);
        for (unsigned k = 0; k < SWITCH; ++k)
            fprintf(stderr, " %llu/%.3f", (unsigned long long)rows[i].calls[k], rows[i].ns[k] / 1e6);
        fprintf(stderr, " %llu\n", (unsigned long long)rows[i].calls[SWITCH]);
    }
    return status;
}
