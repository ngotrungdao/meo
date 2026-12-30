/* Inject a cancellation only after the real handler has staged an answer. */
#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "stop.h"

static unsigned entered, closed, mode, rejected, retired;
static uint8_t input = 42;
static ByteReply active;
static uint64_t ticket;
typedef struct { MeoObject header; int64_t value; } Counter;
static Counter *counter;
static void release_counter(MeoObject *obj) {
    if (((Counter *)obj)->value != 41) abort();
    ++retired;
}
static const MeoTypeInfo info = {sizeof(Counter), release_counter};

__attribute__((no_instrument_function))
void __cyg_profile_func_enter(void *fn, void *caller) {}
__attribute__((no_instrument_function))
void __cyg_profile_func_exit(void *fn, void *caller) {
    if (fn != (void *)DISPATCH || !mode) return;
    if (!meo_reply_current || !meo_reply_current->inside) abort();
    int64_t *edit = meo_reply_field(&counter->header, &counter->value, sizeof(int64_t), 1);
    *edit = 42;
    if (mode == 1) {
        int64_t answer = 11;
        if (!active(ticket, &input, 1, &answer) || answer != 11) abort();
    } else {
        meo_active_runtime->running_coroutine->cancel_requested = 1;
    }
    ++rejected;
}
int64_t dispatchBytes(int64_t flag, ByteReply callback, uint64_t id) {
    if (active) {
        int64_t stale = -1;
        if (!active(ticket, &input, 1, &stale) || stale != -1) abort();
    }
    mode = (unsigned)flag;
    active = callback;
    ticket = id;
    ++entered;
    int64_t answer = -7;
    counter = (Counter *)meo_allocate_object(&info);
    if (!counter) abort();
    counter->value = 41;
    MeoWeakControl *weak = meo_weak_from_owner(&counter->header);
    int stop = callback(id, &input, 1, &answer);
    if (mode ? (!stop || answer != -7) : (stop || answer != 42)) abort();
    if (counter->value != 41) abort();
    meo_weak_release(weak);
    meo_destroy_subtree(&counter->header);
    counter = NULL;
    ++closed;
    return 42;
}
int64_t finished(void) {
    return entered == 3 && closed == 3 && rejected == 2 && !counter ? 42 : 0;
}
static void balanced(void) {
    if (meo_reply_current || meo_default_runtime.coroutines || live_count ||
        total_allocations != total_frees || retired != 3 || entered != closed) abort();
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    int result = run_program(argc, argv);
    return result;
}
