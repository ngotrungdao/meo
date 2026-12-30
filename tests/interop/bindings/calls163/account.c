#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "bindings.c"
#include <provider.c>

static void verify_final(void) {
    if (boardLive() || allocations != releases || live_count || total_allocations != total_frees) abort();
    fprintf(stderr, "owners %u releases %u pending 0\n", allocations, releases);
}
int main(int argc, char **argv) {
    if (atexit(verify_final)) return 91;
    return run_program(argc, argv);
}
