/* Independent providers exercise the private adapter boundary. */
static VoIoBackend immediate, readiness, blocking;
#ifdef VO4_IO_LIMIT_PROBE
#define PROBE_THREADS 2
#else
#define PROBE_THREADS 1
#endif
static VoThread probe_threads[PROBE_THREADS];
static unsigned backend_stopped, backend_drained, late_ack, cancels;
static uint64_t watch_id, running_id;
static VoIoRequest deferred;
static int wake_worker, work_calls, inline_acks;

static int inline_submit(void *context, VoIoRequest request) {
    if (!request.input_size || !request.data[0]) {
#ifdef _WIN32
        SetLastError(4321);
#else
        errno = 4321;
#endif
        return 0;
    }
    if (request.data[0] == 23) {
        deferred = request;
        return 1;
    }
    request.data[0]++;
    if (vo_io_complete(context, request.id, 1, 0) != VO_IO_EARLY) abort();
    return 1;
}

static void inline_cancel(void *context, uint64_t id) {
    if (id != deferred.id || deferred.data[0] != 23) abort();
    deferred.data[0] = 24;
    errno = 123;
    ++inline_acks;
    deferred = (VoIoRequest){0};
    if (vo_io_complete(context, id, 1, 0) != VO_IO_DISCARDED) abort();
}

static int watch_submit(void *context, VoIoRequest request) {
    if (context != &readiness || request.capacity || request.data || watch_id) abort();
    watch_id = request.id;
    return 1;
}

static void watch_cancel(void *context, uint64_t id) {
    if (context != &readiness || id != watch_id) abort();
    ++cancels;
    /* Retain the ID until drain, even when the task goes away. */
}

/* Force timeout after dequeue but before the worker's entry check. */
static void vo_probe_before_work(VoIoOperation *job) {
    if (job->backend != &blocking || vo_io_bytes(job)[0] != 7 ||
        !getenv("VO4_PROBE_SKIP_WORK")) return;
    vo_lock();
    running_id = job->id;
    vo_signal();
    while (!wake_worker && !vo_closing) vo_wait();
    vo_unlock();
}

static int blocking_work(void *context, VoIoRequest request, size_t *written) {
    if (context != &blocking || request.input_size != 1) abort();
    vo_lock();
    if (request.data[0] == 7 && getenv("VO4_PROBE_SKIP_WORK")) abort();
    ++work_calls;
    if (request.data[0] == 7) {
        running_id = request.id;
        vo_signal();
        while (!wake_worker && !vo_closing) vo_wait();
    }
    vo_unlock();
    if (request.data[0] == 99) {
#ifdef _WIN32
        SetLastError(1234);
#else
        errno = 1234;
#endif
        return 0;
    }
    request.data[0]++; /* Native access can continue after cancellation. */
    *written = 1;
    return 1;
}

/* The gated worker and its queued peer each reserve one byte and one
   slot. Check all accounting layers before the worker can acknowledge. */
static void check_blocking_charges_locked(size_t count) {
    if (blocking.pending != count || blocking.bytes != count ||
        vo_io_requests != count || vo_io_buffer_bytes != count) abort();
    VoIoBudget *budget = vo_isolate->io_budget;
    if (budget && (budget->slots != count || budget->bytes != count)) abort();
}

static void wake_cancelled(void *context, uint64_t id) {
    vo_lock();
    if (context != &blocking || id != running_id || wake_worker) abort();
    check_blocking_charges_locked(1);
    wake_worker = 1;
    vo_signal();
    vo_unlock();
}

static void backend_stop(void *context) {
    (void)context;
    ++backend_stopped;
}

static void backend_drain(void *context) {
    if (backend_stopped != 3) abort();
    if (context == &readiness && watch_id) {
        if (getenv("VO4_PROBE_DELAY_ACK")) {
            /* Allow the warning to fire while the cancelled ID is still charged. */
            uint64_t end = vo_deadline_after(3 * VO4_SHUTDOWN_WARNING_MS);
            vo_lock();
            while (vo_millis() < end) vo_io_sleep_locked(end);
            vo_unlock();
        }
        if (readiness.pending != 1 || vo_io_complete(&readiness, watch_id, 0, 0) != VO_IO_DISCARDED ||
            readiness.pending || vo_io_complete(&readiness, watch_id, 0, 0) != VO_IO_STALE) abort();
        ++late_ack;
    }
    if (context == &blocking && work_calls > 3) abort();
    ++backend_drained;
}

void vo_probe_backend_register(void) {
    immediate = (VoIoBackend){.mode = VO_IO_COMPLETION, .limit = 1, .context = &immediate,
        .submit = inline_submit, .cancel = inline_cancel, .stop = backend_stop, .drain = backend_drain};
    readiness = (VoIoBackend){.mode = VO_IO_READINESS, .limit = 1, .context = &readiness,
        .submit = watch_submit, .cancel = watch_cancel, .stop = backend_stop, .drain = backend_drain};
    blocking = (VoIoBackend){.mode = VO_IO_BLOCKING, .limit = 2, .context = &blocking,
        .work = blocking_work, .cancel = wake_cancelled, .stop = backend_stop, .drain = backend_drain,
        .pool = {.threads = probe_threads, .limit = PROBE_THREADS}};
    static VoIoBackend invalid;
    if (vo_io_register(NULL) || vo_io_register(&invalid) ||
        !vo_io_register(&immediate) || vo_io_register(&immediate) ||
        !vo_io_register(&readiness) || !vo_io_register(&blocking)) abort();
}

static VoIoResult probe_submit(VoIoBackend *backend, unsigned char value,
                                   uint64_t *id, VoOwner *guard) {
    int signal = backend == &readiness;
    unsigned long code;
    VoIoResult result = vo_io_submit_code(backend, signal ? NULL : &value, !signal, !signal, id, guard, &code);
    if (code != (result == VO_IO_REJECTED ? 4321ul : 0ul)) abort();
    if (result == VO_IO_NOMEM) {
        fputs("VO4 operation allocation failed\n", stderr);
        vo_cleanup_and_exit();
    }
    return result;
}

void vo_probe_backend_park(void) {
    VoOwner guard;
    uint64_t id;
    if (probe_submit(&immediate, 23, &id, &guard) != VO_IO_ACCEPTED) abort();
    vo_io_wait_ready(id, UINT64_MAX);
    abort();
}

/* Exercise the actual locked scheduler without relying on worker timing.
   The three identities are opaque and never submitted to a provider. */
static void probe_fair_dispatch(void) {
    VoIoPool pool = {0};
    VoIoOperation jobs[10] = {0};
    static VoIsolate owners[3];
    int owner[] = {0,0,0,0,1,1,2,2,0,1};
    int order[] = {0,5,6,2,9,7,8};
    vo_lock();
    for (int i = 0; i < 10; ++i) {
        jobs[i].owner = &owners[owner[i]];
        if (i < 8) vo_io_enqueue_locked(&pool, &jobs[i]);
    }
    /* Cancel a middle job, a tail and another isolate's first job. */
    if (!vo_io_remove_locked(&pool, &jobs[1], 0) ||
        !vo_io_remove_locked(&pool, &jobs[3], 0) ||
        !vo_io_remove_locked(&pool, &jobs[4], 0)) abort();
    for (size_t i = 0; i < sizeof order / sizeof *order; ++i) {
        VoIoOperation *op = &jobs[order[i]];
        if (pool.head != op || !vo_io_remove_locked(&pool, op, 1) ||
            op->queued_next || op->queue_tail || op->next_owner ||
            vo_io_remove_locked(&pool, op, 0)) abort();
        if (!i) {
            vo_io_enqueue_locked(&pool, &jobs[8]);
            vo_io_enqueue_locked(&pool, &jobs[9]);
        }
    }
    if (pool.head || pool.tail) abort();

    /* Keep one isolate saturated while peers repeatedly empty and rejoin.
       Reuse only detached records. No peer may lose a turn to the backlog. */
    for (int i = 0; i < 4; ++i) vo_io_enqueue_locked(&pool, &jobs[i]);
    for (int round = 0; round < 256; ++round) {
        vo_io_enqueue_locked(&pool, &jobs[4]);
        vo_io_enqueue_locked(&pool, &jobs[6]);
        VoIoOperation *turns[] = {&jobs[round % 4], &jobs[4], &jobs[6]};
        for (int i = 0; i < 3; ++i) {
            if (pool.head != turns[i] || !vo_io_remove_locked(&pool, turns[i], 1)) abort();
            if (!i) vo_io_enqueue_locked(&pool, turns[i]);
        }
    }
    for (int i = 0; i < 4; ++i)
        if (pool.head != &jobs[i] || !vo_io_remove_locked(&pool, &jobs[i], 0)) abort();
    if (pool.head || pool.tail) abort();
    vo_unlock();
}

void vo_probe_backend_cases(void) {
    probe_fair_dispatch();
    /* Owner loss must request cancellation before the child unwinds. */
    if (inline_acks != 1 || deferred.id || immediate.pending) abort();
    VoOwner guard, queued, excess;
    uint64_t id, next, rejected;
    size_t written = 0;
    unsigned char out = 0;
#ifdef VO4_IO_LIMIT_PROBE
    /* A cancelled request still holds all four bytes until final access. */
    unsigned char *data;
    id = vo_io_begin(4, &data);
    if (!id) {
        fputs("VO4 operation allocation failed\n", stderr);
        vo_cleanup_and_exit();
    }
    unsigned before = attempts;
    vo_io_cancel(&id);
    if (vo_io_stage(vo_heap, 0, 0, 1, "unexpected allocation") ||
        vo_io_requests != 1 || vo_io_buffer_bytes != 4 ||
        probe_submit(&immediate, 41, &rejected, &guard) != VO_IO_BUSY || rejected) abort();
    data[3] = 1;
    if (vo_io_finish(id, 4, 0) != VO_IO_DISCARDED || vo_io_requests || vo_io_buffer_bytes ||
        attempts != before) abort();
    /* Unread completion and pending watch occupy both slots across providers. */
    if (probe_submit(&immediate, 41, &id, &guard) != VO_IO_ACCEPTED ||
        probe_submit(&readiness, 0, &next, &queued) != VO_IO_ACCEPTED ||
        probe_submit(&blocking, 12, &rejected, &excess) != VO_IO_BUSY || rejected ||
        vo_io_complete(&readiness, next, 0, 0) != VO_IO_EARLY) abort();
    watch_id = 0;
    vo_release_owner();
    vo_release_owner();
    if (vo_io_requests || vo_io_buffer_bytes) abort();
#endif
    if (vo_io_submit(&readiness, NULL, 0, 1, &id, &guard) != VO_IO_INVALID || id ||
        probe_submit(&immediate, 0, &id, &guard) != VO_IO_REJECTED || id) abort();
    if (probe_submit(&immediate, 41, &id, &guard) != VO_IO_ACCEPTED ||
        vo_io_await(id, UINT64_MAX, &out, 1, &written) != VO_IO_COMMITTED ||
        out != 42 || written != 1 || vo_io_complete(&immediate, id, 1, 0) != VO_IO_STALE) abort();
    vo_release_owner();

    /* Cancellation can synchronously publish a terminal notice. */
    if (probe_submit(&immediate, 23, &id, &guard) != VO_IO_ACCEPTED) abort();
    unsigned cleanup_start = attempts;
    errno = 456;
    vo_release_owner();
    if (attempts != cleanup_start || errno != 456 || inline_acks != 2 || deferred.id || vo_io_receive(id, &out, 1, &written) != VO_IO_GONE ||
        out != 42 || written != 1) abort();

    if (probe_submit(&readiness, 0, &id, &guard) != VO_IO_ACCEPTED ||
        vo_io_receive(id, NULL, 0, &written) != VO_IO_WAIT ||
        vo_io_complete(&immediate, id, 0, 0) != VO_IO_STALE ||
        vo_io_complete(&readiness, id, 0, 0) != VO_IO_NOTIFY ||
        vo_io_receive(id, NULL, 0, &written) != VO_IO_COMMITTED || written) abort();
    watch_id = 0;
    vo_release_owner();

    unsigned long code;
    if (probe_submit(&blocking, 99, &id, &guard) != VO_IO_ACCEPTED ||
        !vo_io_wait_ready(id, UINT64_MAX) ||
        vo_io_receive_code(id, &out, 1, &written, &code) != VO_IO_FAILED ||
        code != 1234 || out != 42 || written) abort();
    vo_release_owner();
    if (probe_submit(&blocking, 12, &id, &guard) != VO_IO_ACCEPTED ||
        vo_io_await(id, UINT64_MAX, &out, 1, &written) != VO_IO_COMMITTED ||
        out != 13 || written != 1) abort();
    vo_release_owner();
    if (probe_submit(&blocking, 7, &id, &guard) != VO_IO_ACCEPTED) abort();
    vo_lock();
    while (running_id != id) vo_wait();
    vo_unlock();
    if (probe_submit(&blocking, 8, &next, &queued) != VO_IO_ACCEPTED ||
        probe_submit(&blocking, 9, &rejected, &excess) != VO_IO_BUSY || rejected) abort();
    vo_lock();
    check_blocking_charges_locked(2);
    if (blocking.pool.started != 1 || !blocking.pool.head ||
        blocking.pool.head->id != next || blocking.pool.head != blocking.pool.tail) abort();
    vo_unlock();
    if (vo_io_await(next, vo_deadline_after(0), &out, 1, &written) != VO_IO_TIMEOUT ||
        vo_io_complete(&blocking, next, 0, 0) != VO_IO_STALE) abort();
    vo_release_owner();
    vo_lock();
    check_blocking_charges_locked(1);
    if (blocking.pool.head || blocking.pool.tail || work_calls != (getenv("VO4_PROBE_SKIP_WORK") ? 2 : 3)) abort();
    vo_unlock();
    if (vo_io_await(id, vo_deadline_after(0), &out, 1, &written) != VO_IO_TIMEOUT ||
        !wake_worker || vo_io_receive(id, &out, 1, &written) != VO_IO_GONE) abort();
    vo_release_owner(); /* Only the worker may acknowledge running work. */

    if (probe_submit(&readiness, 0, &id, &guard) != VO_IO_ACCEPTED ||
        vo_io_await(id, vo_millis(), NULL, 0, &written) != VO_IO_TIMEOUT ||
        cancels != 1 || readiness.pending != 1) abort();
    vo_release_owner();
    vo_io_cancel(&id);
    if (cancels != 1) abort();
}
