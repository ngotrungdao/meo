#include "../../../../../tests/memory/allocations/providers/allocation_probe.c"

void gui_mark(int64_t step) {
    static unsigned start;
    if (!step) start = attempts;
    else if (report_attempts)
        fprintf(stderr, "frame attempts %u retained %zu\n", attempts-start, live_bytes);
}
