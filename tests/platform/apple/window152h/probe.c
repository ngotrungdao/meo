#include "bindings.h"
#include <stdlib.h>
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify_window(void) {
    struct MbAnswer a = mb_Desk_c_live();
    if (a.status || a.integer) _Exit(93);
    fprintf(stderr,"live windows 0\n");
}
int main(int argc, char **argv) {
    if (atexit(verify_window)) return 94;
    return measure(argc, argv);
}
