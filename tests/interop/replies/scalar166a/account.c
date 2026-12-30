#define MEO_ALLOCATION_PROBE_ENTRY probe_entry
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"

static void balanced(void) {
    if (meo_reply_current || !settled() || live_count || total_allocations != total_frees)
        abort();
    fprintf(stderr, "opened=%d released=%d stops=%d\n", opened, released, stops);
}

int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    if (argc < 2) return 92;
    fault = argv[1][0] == '0' ? 0 : argv[1][0];
    return probe_entry(argc - 1, argv + 1);
}
