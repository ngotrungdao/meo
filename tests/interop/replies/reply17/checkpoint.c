/* Private C control for the exit checkpoint, after an owned answer
   exists. None of the hooks below are visible in a Meo program. */
#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "checkpoint.h"

static int cancelled, entered, done, discarded, remaining;
typedef struct { MeoObject header; int64_t value; } Counter;
static MeoWeakControl *observation;
static void released(MeoObject *object) {
    if (((Counter *)object)->value != 41) abort();
    ++discarded;
}
static const MeoTypeInfo counter_type = {sizeof(Counter), released};

static void stage_edit(void) {
    Counter *c = (Counter *)meo_weak_target(observation);
    if (!c) abort();
    int64_t *staged = meo_reply_field(&c->header, &c->value, sizeof(c->value), 1);
    *staged = 42;
    if (c->value != 41 || meo_reply_field(&c->header, &c->value, sizeof(c->value), 0) != staged) abort();
}
static CopyReply current;
static uint64_t active;
static void reject(void) {
    uint8_t output = 77;
    uint64_t written = 99;
    if (current(active, NULL, 0, &output, 1, &written) != 1 ||
        output != 77 || written != 99) abort();
}
static MeoString nested(MeoString text) {
    stage_edit();
    reject();
    return meo_string_materialize(text);
}
static MeoString cancel(MeoString text) {
    MeoString owned = meo_string_materialize(text);
    if (!meo_current->atomic_depth) abort();
    if (remaining) {
        --remaining;
        return owned;
    }
    stage_edit();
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
    if (mode == 4) {
        /* The first complete chunk is still private. Cancelling the
           second must leave the published byte and length untouched. */
        uint8_t staged = 0;
        uint64_t consumed = 0;
        remaining = 1;
        if (cb(ticket, &input, 1, &staged, 1, &consumed) || consumed != 1 || staged != input)
            abort();
    }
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
    if (mode == 3) return cancelled == 2 && done == 4 ? 42 : 0;
    MeoOwner owner, view;
    Counter *counter = meo_new_owner(&owner, &counter_type);
    counter->value = 41;
    observation = meo_weak_from_owner(&counter->header);
    meo_track_weak(&view, &observation);
    int64_t result = TEST_INVOKE(mode, mode == 1 ? nested : cancel, NULL, NULL, checkCopy);
    meo_cleanup_to(owner.previous);
    return result;
}
static void balanced(void) {
    if (discarded != 3 || entered != done || meo_reply_current || meo_default_runtime.coroutines ||
        total_allocations != total_frees || live_count) abort();
    fprintf(stderr, "closed=%d cancelled=%d\n", done, cancelled);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    return run_program(argc, argv);
}
