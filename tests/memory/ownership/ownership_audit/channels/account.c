#define MEO_ALLOCATION_PROBE_ENTRY run_channels
#include "../../../allocations/providers/allocation_probe.c"
#ifdef TEST_ROOTS
#include "provider.c"
#endif

/* The probe runs on the current isolate, between operations. Only the pool
   lock protects the registry and queue links. Do not retain stack pointers. */
static unsigned samples, drains, stage_number;
static size_t max_accepted, max_pending;

static int64_t queue_size(MeoChannelQueue q, MeoChannel *channel, int sending, size_t *pending) {
    int64_t n = 0;
    MeoChannelOp *last = NULL;
    for (MeoChannelOp *op = q.first; op; op = op->next) {
        if (++n > 4 || !op->parked || op->channel != channel || op->job != meo_isolate) abort();
        if (channel) {
            if (op->sending != sending || !!op->message != sending) abort();
            if (sending) {
                if (!op->message->heap.bytes) abort();
                *pending += op->message->bytes;
            }
        } else if (op->status != (op->sending ? MEO_SENT : MEO_RECEIVED) ||
                   !!op->message == op->sending) abort();
        last = op;
    }
    if (last != q.last) abort();
    return n;
}

void queues(int64_t senders, int64_t receivers, int64_t accepted, int64_t completed) {
    int64_t tx = 0, rx = 0, buffered = 0;
    size_t pending = 0, bytes = 0;
    meo_lock();
    for (MeoChannel *c = meo_channels; c; c = c->next) {
        tx += queue_size(c->senders, c, 1, &pending);
        rx += queue_size(c->receivers, c, 0, &pending);
        size_t count = 0, charge = 0;
        MeoMessage *last = NULL;
        for (MeoMessage *m = c->first; m; m = m->next) {
            if (++count > c->capacity || !m->heap.bytes) abort();
            charge += m->bytes;
            last = m;
        }
        if (last != c->last || count != c->count || charge != c->bytes || charge > c->limit) abort();
        buffered += count;
        bytes += charge;
    }
    int64_t deliveries = queue_size(meo_isolate->deliveries, NULL, 0, &pending);
    if (tx != senders || rx != receivers || (accepted >= 0 && buffered != accepted) ||
        deliveries != completed) {
        fprintf(stderr, "queue sample %u saw %lld/%lld/%lld/%lld\n", samples + 1,
                (long long)tx, (long long)rx, (long long)buffered, (long long)deliveries);
        abort();
    }
    if (pending > max_pending) max_pending = pending;
    if (bytes > max_accepted) max_accepted = bytes;
    if (accepted < 0) {
        /* Only a successful send leaves a parcel queued. A failed send
           never publishes one. A failed receive copy follows commitment. */
        if (stage_number && buffered != (stage_number == 2)) abort();
        ++drains;
    }
    ++samples;
    meo_unlock();
}

int64_t children_left(void) {
    meo_lock();
    int64_t children = meo_isolate_count - 1;
    if (!children && (meo_isolate->children || meo_channels || meo_channel_heap.bytes)) abort();
    meo_unlock();
    return children;
}

/* The parent awaits its only child. Both other local tasks are parked.
   Separate snapshot allocation sites from the allocation-free queue links. */
void copy_stage(int64_t stage) {
    ledger_lock();
    if (stage != ++stage_number) abort();
    fprintf(stderr, "stage %u attempts %u\n", stage_number, attempts);
    ledger_unlock();
}

static void retired(void) {
    if (meo_channels || meo_channel_heap.bytes || meo_process_heap.bytes ||
        meo_main_heap.bytes || meo_isolate_count != 1 || meo_process_stacks) abort();
#ifdef TEST_ROOTS
    const uint8_t ids[] = {10, 11, 12, 13, 99};
    if (field_opened != 5 || field_released != 5 || field_waiting != 1 ||
        meo_io_pending || meo_io_waits || meo_io_requests || meo_io_buffer_bytes || meo_io_heap.bytes)
        abort();
    for (int i = 0; i < 5; ++i)
        if (field_tokens[i] != ids[i] || field_states[i] != TOKEN_CLOSED) abort();
    fprintf(stderr, "native owners 5 releases 5 pending 0 descendants 0\n");
#endif
    fprintf(stderr, "samples %u drains %u accepted %zu pending %zu retired 0\n",
            samples, drains, max_accepted, max_pending);
}

int main(int argc, char **argv) {
    if (atexit(retired)) return 99;
    return run_channels(argc, argv);
}
