enum { VO_SENT, VO_RECEIVED, VO_FULL, VO_EMPTY, VO_CLOSED, VO_EXPIRED, VO_TOO_LARGE };
struct VoMessage {
    VoMessage *next;
    VoHeap heap;
    size_t bytes;
    void (*drop)(void *);
#ifdef VO4_RUNTIME_VALIDATE
    VoAllocation *objects;
#endif
    long double alignment;
};
struct VoChannelOp {
    VoChannelOp *next;
    VoIsolate *job;
    VoTask *task;
    VoChannel *channel;
    VoMessage *message;
    VoHeap *saved;
#ifdef VO4_RUNTIME_VALIDATE
    VoAllocation *previous;
#endif
    int sending, status, parked;
};
static uint64_t vo_last_channel;
static void vo_channel_init(VoChannel *c, int64_t capacity, int64_t bytes) {
    if (capacity < 0 || bytes <= 0 || (uint64_t)capacity > SIZE_MAX || (uint64_t)bytes > SIZE_MAX) {
        fputs("VO4 invalid channel limits\n", stderr); vo_cleanup_and_exit();
    }
    c->capacity = (size_t)capacity; c->limit = (size_t)bytes;
    vo_lock();
    if (vo_last_channel == UINT64_MAX) {
        vo_unlock(); fputs("VO4 channel IDs exhausted\n", stderr); vo_cleanup_and_exit();
    }
    c->token = ++vo_last_channel; c->next = vo_channels; vo_channels = c;
    vo_unlock();
}
static void vo_message_free(VoMessage *m) {
#ifdef VO4_RUNTIME_VALIDATE
    while (m->objects) {
        VoAllocation *node = m->objects; m->objects = node->links.debug_next;
        vo_debug_register_allocation(node);
    }
#endif
    if (m->drop) m->drop(m + 1);
    if (m->heap.bytes) abort();
    free(m);
}
static void vo_channel_cleanup(void *slot) {
    VoChannelOp *op = slot;
    if (op->saved) { vo_heap = op->saved; vo_snapshotting = 0; }
    if (op->message) vo_message_free(op->message);
}
/* A snapshot may outlive the sending isolate. Neither its envelope nor
   its deep copies may retain that isolate's heap ledger. */
static void vo_message_start(VoChannelOp *op, size_t size, void (*drop)(void *)) {
    op->saved = vo_heap; vo_heap = &vo_channel_heap;
    if (size > SIZE_MAX - sizeof(VoMessage) || !(op->message = calloc(1, sizeof(VoMessage) + size))) {
        vo_out_of_memory("VO4 channel allocation failed\n");
    }
    op->message->drop = drop; op->message->bytes = size;
#ifdef VO4_RUNTIME_VALIDATE
    op->previous = vo_debug_allocations;
#endif
    vo_heap = &op->message->heap; vo_snapshotting = 1;
}
static void vo_message_finish(VoChannelOp *op) {
    vo_heap = op->saved; op->saved = NULL; vo_snapshotting = 0;
    VoMessage *m = op->message;
    m->bytes += m->heap.bytes;
#ifdef VO4_RUNTIME_VALIDATE
    while (vo_debug_allocations != op->previous) {
        VoAllocation *node = vo_debug_allocations;
        vo_debug_unregister_allocation(node);
        node->links.debug_next = m->objects; m->objects = node;
    }
#endif
}
static void vo_channel_enqueue(VoChannelQueue *q, VoChannelOp *op) {
    if (q->last) q->last->next = op; else q->first = op;
    q->last = op;
}
static void vo_channel_unlink(VoChannelOp *op) {
    VoChannelQueue *q = !op->channel ? &op->job->deliveries :
                        op->sending ? &op->channel->senders : &op->channel->receivers;
    VoChannelOp **link = &q->first, *prev = NULL;
    while (*link != op) { prev = *link; link = &prev->next; }
    *link = op->next;
    if (q->last == op) q->last = prev;
    op->channel = NULL; op->next = NULL;
}
static void vo_channel_complete(VoChannelOp *op, int status) {
    vo_channel_unlink(op);
    op->status = status;
    if (op->parked) {
        vo_channel_enqueue(&op->job->deliveries, op);
        vo_notify_locked(op->job);
    }
}
static int vo_channel_stopped(VoChannelOp *op) {
    return op && (__atomic_load_n(&op->job->stop, __ATOMIC_ACQUIRE) ||
                  __atomic_load_n(&vo_shutdown_requested, __ATOMIC_ACQUIRE));
}
/* The pool lock is the commit point. Never run destructors under it. */
static void vo_channel_pump(VoChannel *c) {
    for (;;) {
        VoChannelOp *tx = c->senders.first, *rx = c->receivers.first;
        if (vo_channel_stopped(tx)) { vo_channel_complete(tx, VO_EXPIRED); continue; }
        if (vo_channel_stopped(rx)) { vo_channel_complete(rx, VO_EXPIRED); continue; }
        if (tx && c->closed) { vo_channel_complete(tx, VO_CLOSED); continue; }
        if (rx && c->first) {
            VoMessage *m = c->first; c->first = m->next; m->next = NULL;
            if (!c->first) c->last = NULL;
            --c->count; c->bytes -= m->bytes; rx->message = m;
            vo_channel_complete(rx, VO_RECEIVED);
        } else if (rx && c->closed) vo_channel_complete(rx, VO_CLOSED);
        else if (rx && tx) {
            rx->message = tx->message; tx->message = NULL;
            vo_channel_complete(tx, VO_SENT); vo_channel_complete(rx, VO_RECEIVED);
        } else if (tx && c->count < c->capacity && tx->message->bytes <= c->limit - c->bytes) {
            VoMessage *m = tx->message; tx->message = NULL;
            if (c->last) c->last->next = m; else c->first = m;
            c->last = m; ++c->count; c->bytes += m->bytes;
            vo_channel_complete(tx, VO_SENT);
        } else return;
    }
}
static void vo_channel_cancel(VoTask *task) {
    vo_lock();
    VoChannelOp *op = task->channel_wait; task->channel_wait = NULL;
    VoChannel *c = op->channel;
    vo_channel_unlink(op);
    if (c) vo_channel_pump(c);
    vo_unlock();
}
static void vo_channel_collect(void) {
    vo_lock();
    while (vo_isolate->deliveries.first) {
        VoChannelOp *op = vo_isolate->deliveries.first;
        vo_channel_unlink(op);
        op->task->channel_wait = NULL;
        vo_task_queue(op->task, 0);
    }
    vo_unlock();
}
static int vo_channel_run(VoChannelOp *op, uint64_t token, int sending, int block) {
    if (block) vo_task_prepare_wait();
    else vo_co_checkpoint();
    vo_lock();
    VoChannel *c = vo_channels;
    while (c && c->token != token) c = c->next;
    if (!c) { vo_unlock(); return VO_EXPIRED; }
    if (sending && c->closed) { vo_unlock(); return VO_CLOSED; }
    if (sending && op->message->bytes > c->limit) { vo_unlock(); return VO_TOO_LARGE; }
    VoChannelQueue *q = sending ? &c->senders : &c->receivers;
    op->job = vo_isolate; op->channel = c; op->sending = sending;
    vo_channel_enqueue(q, op);
    vo_channel_pump(c);
    if (op->channel && !block) vo_channel_complete(op, sending ? VO_FULL : VO_EMPTY);
    if (op->channel) { op->parked = 1; op->task = vo_current; vo_current->channel_wait = op; }
    vo_unlock();
    if (op->parked) vo_task_park();
    return op->status;
}
static int vo_channel_close(VoChannel *c) {
    vo_lock(); c->closed = 1; vo_channel_pump(c); vo_unlock(); return VO_CLOSED;
}
static void vo_channel_destroy(VoObject *object) {
    VoChannel *c = (VoChannel *)object;
    if (!c->token) return;
    vo_lock();
    VoChannel **link = &vo_channels;
    while (*link != c) link = &(*link)->next;
    *link = c->next;
    while (c->senders.first) vo_channel_complete(c->senders.first, VO_EXPIRED);
    while (c->receivers.first) vo_channel_complete(c->receivers.first, VO_EXPIRED);
    vo_unlock();
    while (c->first) {
        VoMessage *m = c->first; c->first = m->next; vo_message_free(m);
    }
}
