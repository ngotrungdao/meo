#include "trial.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"

static void verify_native(void) {
    int mask = trial_live();
    fprintf(stderr, "native balance %d\n", mask);
    if (mask)
        _Exit(93);
}

int main(int argc, char **argv) {
    if (trial_start() || atexit(verify_native))
        return 94;
    return measure(argc, argv);
}
