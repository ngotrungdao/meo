#include "bindings.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void cleared(void) {
    if (meo_callback_live || meo_io_requests || meo_io_buffer_bytes) _Exit(93);
}
int main(int argc, char **argv) {
    if (atexit(cleared)) return 94;
    return measure(argc, argv);
}
