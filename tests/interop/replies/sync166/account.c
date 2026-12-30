/* Inspect the generated, task-free program at shutdown, including fatal exits. */
#define MEO_ALLOCATION_PROBE_ENTRY probe_entry
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"

static void balanced(void) {
    if (meo_reply_current || !settled() || sqlite3_shutdown() || sqlite3_memory_used() ||
        live_count || total_allocations != total_frees) abort();
    fprintf(stderr, "db=%d stmt=%d drops=%d calls=%d stops=%d sqlite_live=0\n",
            closes, finalized, drops, calls, stops);
}

int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    return probe_entry(argc, argv);
}
