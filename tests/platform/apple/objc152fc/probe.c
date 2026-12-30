#include "bindings.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify_native(void) {
    int live = button_live();
    fprintf(stderr, "native balance %d\n", live);
    if (live)
        _Exit(93);
}
int main(int argc, char **argv) {
    if (atexit(verify_native))
        return 94;
    return measure(argc, argv);
}
