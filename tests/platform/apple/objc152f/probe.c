/* The generated Meo runtime and the loaded provider have different
   allocators. Reconcile both even when a fatal runtime exit skips main. */
#include "badge.h"
#define MEO_ALLOCATION_PROBE_ENTRY run_badge
#include "../../../memory/allocations/providers/allocation_probe.c"

static void check_badges(void) {
    if (badge_count(BADGE_ALLOC) != badge_count(BADGE_FREE) ||
        badge_count(BADGE_OBJECT) != badge_count(BADGE_DEALLOC) ||
        badge_count(BADGE_ATTACH) != badge_count(BADGE_DETACH) ||
        badge_count(BADGE_ACTIVE) != 0) {
        fputs("badge resource imbalance\n", stderr);
        _Exit(93);
    }
    fprintf(stderr, "badge owners %d released %d\n", badge_count(BADGE_ALLOC), badge_count(BADGE_FREE));
}

int main(int argc, char **argv) {
    if (badge_start() || atexit(check_badges))
        return 94;
    return run_badge(argc, argv);
}
