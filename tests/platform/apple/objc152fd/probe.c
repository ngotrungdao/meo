#include "bindings.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify_native(void) {
    fprintf(stderr, "ledger");
    for (int i = 0; i < 16; i++) fprintf(stderr, " %d", ticket_audit(i));
    fprintf(stderr, "\n");
    if (ticket_audit(0) || ticket_audit(1) || ticket_audit(2) || ticket_audit(3) || ticket_audit(15)) _Exit(93);
}
int main(int argc, char **argv) {
    if (atexit(verify_native)) return 94;
    return measure(argc, argv);
}
