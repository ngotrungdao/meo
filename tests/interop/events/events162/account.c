/* Track the real generated channels separately from the runtime ledger. */
static void drain_failed_run(void);
#define MEO_TEST_CALLBACK_DRAIN() drain_failed_run()
#define MEO_ALLOCATION_PROBE_ENTRY run_checked
#include "../../../memory/allocations/providers/allocation_probe.c"

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "account line %d: %s\n", \
    __LINE__, #expr); abort(); } } while (0)

static unsigned mode, persistent, native_calls, allocated, released, peak_channels;
static void *channel_alloc(size_t n, size_t bytes) {
    CHECK(n == 1 && bytes == 592);
    ++native_calls;
    if ((mode == 1 || mode == 2) &&
        (native_calls == mode || (persistent && native_calls > mode))) return NULL;
    void *ptr = calloc(n, bytes);
    CHECK(ptr);
    ++allocated;
    if (allocated - released > peak_channels) peak_channels = allocated - released;
    return ptr;
}
static void channel_free(void *ptr) { CHECK(ptr); ++released; free(ptr); }

#define calloc channel_alloc
#define free channel_free
#include "bindings.c"
#undef free
#undef calloc
#define command provider_command
#include <provider.c>
#undef command

/* The production fixture uses explicit signals for delayed acknowledgements.
   After a fatal allocation failure there may be no task to send those
   signals. The test provider completes its stopped streams at drain. */
static void drain_failed_run(void) {
    if (!fail_at || attempts < fail_at) return;
    meo_unlock();
    for (int i = 0; i < 2; ++i) {
        if (streams[i].done) acknowledge(&streams[i]);
    }
    meo_lock();
}

static void checkpoint(unsigned live) {
    meo_lock();
    CHECK(meo_callback_live == live && meo_io_requests == live);
    CHECK(meo_io_buffer_bytes == MEO_CALLBACK_CHARGE * live);
    CHECK(allocated - released == live);
    size_t total = 0;
    for (int i = 0; i < 2; ++i) total += atomic_load(&meo_events_listen_events_records[i].reserved);
    CHECK(total == live * sizeof(meo_events_listen_events_channel));
    meo_unlock();
}

int command(int n) {
    if (n == -10) return (int)mode;
    if (n == -11) return (int)persistent;
    if (n == -1 || n == -6) checkpoint(1);
    if (n == -3 || n == -4 || n == -5) checkpoint(2);
    int result = provider_command(n);
    if (n == -4 || n == -5) checkpoint(1);
    return result;
}

static void check_final(void) {
    CHECK(allocated == released && balance() >= 0);
    CHECK(!meo_callback_live && !meo_io_pending && !meo_io_waits &&
          !meo_io_requests && !meo_io_buffer_bytes && !meo_io_heap.bytes);
    for (int i = 0; i < 2; ++i) {
        CHECK(!meo_events_listen_events_records[i].current &&
              !atomic_load(&meo_events_listen_events_records[i].reserved));
        fprintf(stderr, "starts%d %u stops%d %u acks%d %u\n", i, started[i],
                i, stopped[i], i, acknowledged[i]);
    }
    fprintf(stderr, "channels %u frees %u rejected %u max_channels %u channel_bytes %zu "
            "table_bytes %zu runtime_bytes %zu charge %zu pending 0\n",
            allocated, released, rejected_starts, peak_channels, sizeof(meo_events_listen_events_channel),
            sizeof meo_events_listen_events_records, sizeof(MeoCallbackRegistration), (size_t)MEO_CALLBACK_CHARGE);
}

int main(int argc, char **argv) {
    if (atexit(check_final)) return 91;
#ifdef DENY_BUDGET
    mode = 3;
#else
    if (argc == 3 && !strncmp(argv[1], "native", 6)) {
        mode = (unsigned)(argv[1][6] - '0');
        persistent = !strcmp(argv[2], "repeat");
    }
#endif
    /* Native denial is independent of the runtime allocation injector. */
    int result = run_checked(mode ? 1 : argc, argv);
    if (!result) {
        if (mode == 3) CHECK(native_calls == 2 && balance() == 2 && !started[1]);
        else if (mode) CHECK(native_calls == mode + 1 && allocated == mode - persistent && !started[1]);
        else CHECK(allocated == 7 && started[0] == 3 && started[1] == 3 && rejected_starts == 1);
    }
    return result;
}
