#define MEO_ALLOCATION_PROBE_ENTRY measure
#include "../../../memory/allocations/providers/allocation_probe.c"
int main(int argc, char **argv) { return measure(argc, argv); }
