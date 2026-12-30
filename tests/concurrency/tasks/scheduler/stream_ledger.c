/* Fail immediately after the first accepted descriptor is acquired.
   No allocator calls are needed to report shutdown or release it. */
static int deny_stream_commit(void);
#define MEO_PROBE_FAIL_RESERVATION deny_stream_commit
#define MEO_ALLOCATION_PROBE_ENTRY run_tracked
#include "../../../memory/allocations/providers/allocation_probe.c"

static int deny;
static int deny_stream_commit(void) {
    if (!deny || __atomic_load_n(&meo_tcp_acquired, __ATOMIC_RELAXED) != 3) return 0;
    if (--deny) return 0;
    fputs("denied commit\n", stderr);
    return 1;
}

static void report_streams(void) {
    fprintf(stderr, "sockets %zu/%zu live %zu\n", meo_tcp_closed, meo_tcp_acquired, meo_tcp_live);
    if (meo_tcp_closed != meo_tcp_acquired || meo_tcp_live || meo_tcp_watches ||
        meo_tcp_close_errors || meo_tcp_cleanup_errors || meo_ready_deferred || meo_io_pending) abort();
}

int main(int argc, char **argv) {
    if (atexit(report_streams)) return 98;
    const char *site = getenv("MEO_STREAM_DENY");
    deny = site ? atoi(site) : 0;
    return run_tracked(argc, argv);
}
