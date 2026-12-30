#include "bindings.h"
#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
static void verify(void) {
    fprintf(stderr,"ledger");
    for (int i=0;i<18;i++) fprintf(stderr," %d",bf_count(i));
    fprintf(stderr,"\n");
    if (meo_callback_live || meo_io_requests || meo_io_buffer_bytes ||
        bf_count(0)!=bf_count(1) || bf_count(2)!=bf_count(3) || bf_count(4)!=bf_count(5) ||
        bf_count(4)!=bf_count(6) || bf_count(7)!=bf_count(8) || bf_count(9)!=bf_count(10) ||
        bf_count(16)!=bf_count(17)) _Exit(93);
}
int main(int argc,char **argv) {
    if (atexit(verify)) return 94;
    return measure(argc,argv);
}
