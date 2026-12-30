#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "bindings.c"
#include <provider.c>

static void verify_final(void) {
#ifdef VERIFY_CANCEL
    if (cancels != 1 || deferred != 1 || retires != 1) abort();
#endif
    if (opened != closed || pending || starts != drains || drains != acknowledgements ||
        live_count || total_allocations != total_frees || meo_io_pending || meo_io_waits ||
        meo_io_requests || meo_io_buffer_bytes || meo_io_heap.bytes) abort();
    fprintf(stderr, "owners %d releases %d pending 0\n", (int)opened, (int)closed);
}

int main(int argc, char **argv) {
    if (atexit(verify_final)) return 91;
    return run_program(argc, argv);
}
