enum { MEO_SENT, MEO_RECEIVED, MEO_FULL, MEO_EMPTY, MEO_CLOSED, MEO_EXPIRED, MEO_TOO_LARGE };
struct MeoMessage {
    MeoMessage *next;
    MeoHeap heap;
    size_t bytes;
    void (*drop)(void *);
#ifdef MEO_RUNTIME_VALIDATE
    MeoAllocation *objects;
#endif
    long double alignment;
};
struct MeoChannelOp {
    MeoChannelOp *next;
    MeoIsolate *job;
    MeoTask *task;
    MeoChannel *channel;
    MeoMessage *message;
    MeoHeap *saved;
#ifdef MEO_RUNTIME_VALIDATE
    MeoAllocation *previous;
#endif
    int sending, status, parked;
};
static uint64_t meo_last_channel;
static void meo_channel_init(MeoChannel *c, int64_t capacity, int64_t bytes) {
    if (capacity < 0 || bytes <= 0 || (uint64_t)capacity > SIZE_MAX || (uint64_t)bytes > SIZE_MAX) {
        fputs("MEO invalid channel limits\n", stderr); meo_cleanup_and_exit();
    }
    c->capacity = (size_t)capacity; c->limit = (size_t)bytes;
    meo_lock();
    if (meo_last_channel == UINT64_MAX) {
        meo_unlock(); fputs("MEO channel IDs exhausted\n", stderr); meo_cleanup_and_exit();
    }
    c->token = ++meo_last_channel; c->next = meo_channels; meo_channels = c;
    meo_unlock();
}
static void meo_message_free(MeoMessage *m) {
#ifdef MEO_RUNTIME_VALIDATE
    while (m->objects) {
        MeoAllocation *node = m->objects; m->objects = node->links.debug_next;
        meo_debug_register_allocation(node);
    }
#endif
    if (m->drop) m->drop(m + 1);
    if (m->heap.bytes) abort();
    free(m);
}
static void meo_channel_cleanup(void *slot) {
    MeoChannelOp *op = slot;
    if (op->saved) { meo_heap = op->saved; meo_snapshotting = 0; }
    if (op->message) meo_message_free(op->message);
}
/* A snapshot may outlive the sending isolate. Neither its envelope nor
   its deep copies may retain that isolate's heap ledger. */
static void meo_message_start(MeoChannelOp *op, size_t size, void (*drop)(void *)) {
    op->saved = meo_heap; meo_heap = &meo_channel_heap;
    if (size > SIZE_MAX - sizeof(MeoMessage) || !(op->message = calloc(1, sizeof(MeoMessage) + size))) {
        meo_out_of_memory("MEO channel allocation failed\n");
    }
    op->message->drop = drop; op->message->bytes = size;
#ifdef MEO_RUNTIME_VALIDATE
    op->previous = meo_debug_allocations;
#endif
    meo_heap = &op->message->heap; meo_snapshotting = 1;
}
static void meo_message_finish(MeoChannelOp *op) {
    meo_heap = op->saved; op->saved = NULL; meo_snapshotting = 0;
    MeoMessage *m = op->message;
    m->bytes += m->heap.bytes;
#ifdef MEO_RUNTIME_VALIDATE
    while (meo_debug_allocations != op->previous) {
        MeoAllocation *node = meo_debug_allocations;
        meo_debug_unregister_allocation(node);
        node->links.debug_next = m->objects; m->objects = node;
    }
#endif
}
static void meo_channel_enqueue(MeoChannelQueue *q, MeoChannelOp *op) {
    if (q->last) q->last->next = op; else q->first = op;
    q->last = op;
}
static void meo_channel_unlink(MeoChannelOp *op) {
    MeoChannelQueue *q = !op->channel ? &op->job->deliveries :
                        op->sending ? &op->channel->senders : &op->channel->receivers;
    MeoChannelOp **link = &q->first, *prev = NULL;
    while (*link != op) { prev = *link; link = &prev->next; }
    *link = op->next;
    if (q->last == op) q->last = prev;
    op->channel = NULL; op->next = NULL;
}
static void meo_channel_complete(MeoChannelOp *op, int status) {
    meo_channel_unlink(op);
    op->status = status;
    if (op->parked) {
        meo_channel_enqueue(&op->job->deliveries, op);
        meo_notify_locked(op->job);
    }
}
static int meo_channel_stopped(MeoChannelOp *op) {
    return op && (__atomic_load_n(&op->job->stop, __ATOMIC_ACQUIRE) ||
                  __atomic_load_n(&meo_shutdown_requested, __ATOMIC_ACQUIRE));
}
/* The pool lock is the commit point. Never run destructors under it. */
static void meo_channel_pump(MeoChannel *c) {
    for (;;) {
        MeoChannelOp *tx = c->senders.first, *rx = c->receivers.first;
        if (meo_channel_stopped(tx)) { meo_channel_complete(tx, MEO_EXPIRED); continue; }
        if (meo_channel_stopped(rx)) { meo_channel_complete(rx, MEO_EXPIRED); continue; }
        if (tx && c->closed) { meo_channel_complete(tx, MEO_CLOSED); continue; }
        if (rx && c->first) {
            MeoMessage *m = c->first; c->first = m->next; m->next = NULL;
            if (!c->first) c->last = NULL;
            --c->count; c->bytes -= m->bytes; rx->message = m;
            meo_channel_complete(rx, MEO_RECEIVED);
        } else if (rx && c->closed) meo_channel_complete(rx, MEO_CLOSED);
        else if (rx && tx) {
            rx->message = tx->message; tx->message = NULL;
            meo_channel_complete(tx, MEO_SENT); meo_channel_complete(rx, MEO_RECEIVED);
        } else if (tx && c->count < c->capacity && tx->message->bytes <= c->limit - c->bytes) {
            MeoMessage *m = tx->message; tx->message = NULL;
            if (c->last) c->last->next = m; else c->first = m;
            c->last = m; ++c->count; c->bytes += m->bytes;
            meo_channel_complete(tx, MEO_SENT);
        } else return;
    }
}
static void meo_channel_cancel(MeoTask *task) {
    meo_lock();
    MeoChannelOp *op = task->channel_wait; task->channel_wait = NULL;
    MeoChannel *c = op->channel;
    meo_channel_unlink(op);
    if (c) meo_channel_pump(c);
    meo_unlock();
}
static void meo_channel_collect(void) {
    meo_lock();
    while (meo_isolate->deliveries.first) {
        MeoChannelOp *op = meo_isolate->deliveries.first;
        meo_channel_unlink(op);
        op->task->channel_wait = NULL;
        meo_task_queue(op->task, 0);
    }
    meo_unlock();
}
static int meo_channel_run(MeoChannelOp *op, uint64_t token, int sending, int block) {
    if (block) meo_task_prepare_wait();
    else meo_co_checkpoint();
    meo_lock();
    MeoChannel *c = meo_channels;
    while (c && c->token != token) c = c->next;
    if (!c) { meo_unlock(); return MEO_EXPIRED; }
    if (sending && c->closed) { meo_unlock(); return MEO_CLOSED; }
    if (sending && op->message->bytes > c->limit) { meo_unlock(); return MEO_TOO_LARGE; }
    MeoChannelQueue *q = sending ? &c->senders : &c->receivers;
    op->job = meo_isolate; op->channel = c; op->sending = sending;
    meo_channel_enqueue(q, op);
    meo_channel_pump(c);
    if (op->channel && !block) meo_channel_complete(op, sending ? MEO_FULL : MEO_EMPTY);
    if (op->channel) { op->parked = 1; op->task = meo_current; meo_current->channel_wait = op; }
    meo_unlock();
    if (op->parked) meo_task_park();
    return op->status;
}
static int meo_channel_close(MeoChannel *c) {
    meo_lock(); c->closed = 1; meo_channel_pump(c); meo_unlock(); return MEO_CLOSED;
}
static void meo_channel_destroy(MeoObject *object) {
    MeoChannel *c = (MeoChannel *)object;
    if (!c->token) return;
    meo_lock();
    MeoChannel **link = &meo_channels;
    while (*link != c) link = &(*link)->next;
    *link = c->next;
    while (c->senders.first) meo_channel_complete(c->senders.first, MEO_EXPIRED);
    while (c->receivers.first) meo_channel_complete(c->receivers.first, MEO_EXPIRED);
    meo_unlock();
    while (c->first) {
        MeoMessage *m = c->first; c->first = m->next; meo_message_free(m);
    }
}
