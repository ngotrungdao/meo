/* Keep the generated unit and the C consumer in separate translation units. */
#define MEO_LIBRARY_RUNTIME
#define MEO_RUNTIME_VALIDATE
#define MEO_TRACK_REALLOC
#define MEO_ALLOCATION_PROBE_ENTRY shared_unused_entry
static int sample_main(void) { return 1; }
#include "allocation_probe.c"

void shared_arm(unsigned at, int persistent) {
    if (live_count || live_bytes || total_allocations != total_frees) abort();
    attempts = 0;
    fail_at = at;
    fail_continuously = persistent;
}

unsigned shared_finish(void) {
    if (live_count || live_bytes || total_allocations != total_frees ||
        (fail_at && attempts < fail_at)) abort();
    return attempts;
}

size_t shared_peak(void) { return peak_live_bytes; }

#ifdef _WIN32
static DWORD WINAPI try_busy(void *ctx) {
#else
static void *try_busy(void *ctx) {
#endif
    if (meo_library_context_enter(ctx) != MEO_LIBRARY_BUSY) abort();
    return 0;
}

void shared_exclusion(void *ctx) {
    if (meo_library_context_enter(ctx) != MEO_LIBRARY_OK ||
        meo_library_context_enter(ctx) != MEO_LIBRARY_REENTRANT) abort();
#ifdef _WIN32
    HANDLE worker = CreateThread(NULL, 0, try_busy, ctx, 0, NULL);
    if (!worker || WaitForSingleObject(worker, INFINITE) != WAIT_OBJECT_0 ||
        !CloseHandle(worker)) abort();
#else
    pthread_t worker;
    if (pthread_create(&worker, NULL, try_busy, ctx) || pthread_join(worker, NULL)) abort();
#endif
    meo_library_context_leave(ctx);
}
