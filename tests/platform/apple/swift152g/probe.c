#include "bindings.h"
#include <stdlib.h>
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify(void) {
    if (meter_count(0)!=meter_count(1) || meter_count(2)!=meter_count(3)) _Exit(93);
    fprintf(stderr,"objects %d released %d\n",meter_count(0),meter_count(3));
}
int main(int argc, char **argv) {
    if (atexit(verify)) return 94;
    return measure(argc, argv);
}
