#include "bindings.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify_native(void) {
    fprintf(stderr, "ledger");
    for (int i = 0; i < 16; i++) fprintf(stderr, " %d", panel_count(i));
    fprintf(stderr, "\n");
    if (panel_count(0) != panel_count(1) || panel_count(2) != panel_count(3)
        || panel_count(4) || panel_count(5) || panel_count(6)
        || panel_count(13) || panel_count(14)) _Exit(93);
}
int main(int argc, char **argv) {
    if (atexit(verify_native)) return 94;
    return measure(argc, argv);
}
