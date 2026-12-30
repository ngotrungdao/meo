#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"
static void balanced(void) {
    if (opened != closed || meo_reply_current || live_count || total_allocations != total_frees) abort();
    fprintf(stderr, "owners %d releases %d pending 0\n", opened, closed);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    if (argc == 2 && (!strcmp(argv[1], "unicode") || !strcmp(argv[1], "overflow"))) {
        fault = !strcmp(argv[1], "unicode") ? 1 : 2;
        argv[1] = "count";
    }
    return run_program(argc, argv);
}
