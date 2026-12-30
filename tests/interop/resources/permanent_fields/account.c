#define MEO_ALLOCATION_PROBE_ENTRY run_fields
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"

static void verify_retired(void) {
    if (field_opened != field_released) abort();
#ifdef MEO_ASYNC_OPERATIONS
    if (meo_io_pending || meo_io_waits || meo_io_requests ||
        meo_io_buffer_bytes || meo_io_heap.bytes) abort();
#endif
#ifdef MEO_ASYNC_LIBRARY
    if (meo_library_backend.pool.running || meo_library_backend.pool.busy ||
        meo_library_backend.pool.head || meo_library_backend.pool.tail) abort();
#endif
    for (int i = 0; i < field_opened; ++i) {
        if (field_states[i] != TOKEN_CLOSED) abort();
    }
    fprintf(stderr, "owners %d releases %d pending 0\n", (int)field_opened, (int)field_released);
}

int main(int argc, char **argv) {
    if (atexit(verify_retired)) return 91;
    return run_fields(argc, argv);
}
