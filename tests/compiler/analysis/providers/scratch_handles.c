/* Run the public consumer once to initialize the CRT, then check that
   another full round of exceptions and successful calls retains no handles. */
#include <windows.h>
#define main scratch_consumer
#include "consumer.c"
#undef main

int main(void) {
    DWORD before, after;
    if (scratch_consumer() || !GetProcessHandleCount(GetCurrentProcess(), &before))
        return 1;
    if (scratch_consumer() || !GetProcessHandleCount(GetCurrentProcess(), &after))
        return 1;
    if (after > before) {
        fprintf(stderr, "scratch handles grew from %lu to %lu\n", before, after);
        return 1;
    }
    return 0;
}
