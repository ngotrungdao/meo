/* Private C control for the exit checkpoint, after an owned answer
   exists. None of the hooks below are visible in a Meo program. */
#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "allocation_probe.c"
#include "checkpoint.h"

static int cancelled, entered, done;
static CopyReply current;
static uint64_t active;
static void reject(void) {
    uint8_t output = 77;
    uint64_t written = 99;
    if (current(active, NULL, 0, &output, 1, &written) != 1 ||
        output != 77 || written != 99) abort();
}
static MeoString nested(MeoString text) {
    reject();
    return meo_string_materialize(text);
}
static MeoString cancel(MeoString text) {
    MeoString owned = meo_string_materialize(text);
    if (!meo_current->atomic_depth) abort();
    ++cancelled;
    meo_active_runtime->running_coroutine->cancel_requested = 1;
    return owned;
}
int64_t checkCopy(int64_t mode, CopyReply cb, uint64_t ticket) {
    ++entered;
    current = cb;
    active = ticket;
    uint8_t input = 42, output = 77;
    uint64_t written = 99;
    int status = cb(ticket, &input, 1, &output, 1, &written);
    if (mode) {
        if (status != 1 || written != 99 || output != 77) abort();
        reject();
    } else if (status || written != 1 || output != 42) abort();
    ++done;
    return 42;
}
int64_t exercise(int64_t mode) {
    reject(); /* Late call to the expired ticket. */
    if (mode == 3) return cancelled == 1 && done == 3 ? 42 : 0;
    return TEST_INVOKE(mode, mode == 1 ? nested : cancel, checkCopy);
}
static void balanced(void) {
    if (entered != done || meo_reply_current || meo_default_runtime.coroutines ||
        total_allocations != total_frees || live_count) abort();
    fprintf(stderr, "closed=%d cancelled=%d\n", done, cancelled);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    return run_program(argc, argv);
}
