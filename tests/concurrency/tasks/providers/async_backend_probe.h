/* Independent providers exercise the private adapter boundary. */
static MeoIoBackend immediate, readiness, blocking;
#ifdef MEO_IO_LIMIT_PROBE
#define PROBE_THREADS 2
#else
#define PROBE_THREADS 1
#endif
static MeoThread probe_threads[PROBE_THREADS];
static unsigned backend_stopped, backend_drained, late_ack, cancels;
static uint64_t watch_id, running_id;
static MeoIoRequest deferred;
static int wake_worker, work_calls, inline_acks;

static int inline_submit(void *context, MeoIoRequest request) {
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
    if (meo_io_complete(context, request.id, 1, 0) != MEO_IO_EARLY) abort();
    return 1;
}

static void inline_cancel(void *context, uint64_t id) {
    if (id != deferred.id || deferred.data[0] != 23) abort();
    deferred.data[0] = 24;
    errno = 123;
    ++inline_acks;
    deferred = (MeoIoRequest){0};
    if (meo_io_complete(context, id, 1, 0) != MEO_IO_DISCARDED) abort();
}

static int watch_submit(void *context, MeoIoRequest request) {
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
static void meo_probe_before_work(MeoIoOperation *job) {
    if (job->backend != &blocking || meo_io_bytes(job)[0] != 7 ||
        !getenv("MEO_PROBE_SKIP_WORK")) return;
    meo_lock();
    running_id = job->id;
    meo_signal();
    while (!wake_worker && !meo_closing) meo_wait();
    meo_unlock();
}

static int blocking_work(void *context, MeoIoRequest request, size_t *written) {
    if (context != &blocking || request.input_size != 1) abort();
    meo_lock();
    if (request.data[0] == 7 && getenv("MEO_PROBE_SKIP_WORK")) abort();
    ++work_calls;
    if (request.data[0] == 7) {
        running_id = request.id;
        meo_signal();
        while (!wake_worker && !meo_closing) meo_wait();
    }
    meo_unlock();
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
        meo_io_requests != count || meo_io_buffer_bytes != count) abort();
    MeoIoBudget *budget = meo_isolate->io_budget;
    if (budget && (budget->slots != count || budget->bytes != count)) abort();
}

static void wake_cancelled(void *context, uint64_t id) {
    meo_lock();
    if (context != &blocking || id != running_id || wake_worker) abort();
    check_blocking_charges_locked(1);
    wake_worker = 1;
    meo_signal();
    meo_unlock();
}

static void backend_stop(void *context) {
    (void)context;
    ++backend_stopped;
}

static void backend_drain(void *context) {
    if (backend_stopped != 3) abort();
    if (context == &readiness && watch_id) {
        if (getenv("MEO_PROBE_DELAY_ACK")) {
            /* Allow the warning to fire while the cancelled ID is still charged. */
            uint64_t end = meo_deadline_after(3 * MEO_SHUTDOWN_WARNING_MS);
            meo_lock();
            while (meo_millis() < end) meo_io_sleep_locked(end);
            meo_unlock();
        }
        if (readiness.pending != 1 || meo_io_complete(&readiness, watch_id, 0, 0) != MEO_IO_DISCARDED ||
            readiness.pending || meo_io_complete(&readiness, watch_id, 0, 0) != MEO_IO_STALE) abort();
        ++late_ack;
    }
    if (context == &blocking && work_calls > 3) abort();
    ++backend_drained;
}

void meo_probe_backend_register(void) {
    immediate = (MeoIoBackend){.mode = MEO_IO_COMPLETION, .limit = 1, .context = &immediate,
        .submit = inline_submit, .cancel = inline_cancel, .stop = backend_stop, .drain = backend_drain};
    readiness = (MeoIoBackend){.mode = MEO_IO_READINESS, .limit = 1, .context = &readiness,
        .submit = watch_submit, .cancel = watch_cancel, .stop = backend_stop, .drain = backend_drain};
    blocking = (MeoIoBackend){.mode = MEO_IO_BLOCKING, .limit = 2, .context = &blocking,
        .work = blocking_work, .cancel = wake_cancelled, .stop = backend_stop, .drain = backend_drain,
        .pool = {.threads = probe_threads, .limit = PROBE_THREADS}};
    static MeoIoBackend invalid;
    if (meo_io_register(NULL) || meo_io_register(&invalid) ||
        !meo_io_register(&immediate) || meo_io_register(&immediate) ||
        !meo_io_register(&readiness) || !meo_io_register(&blocking)) abort();
}

static MeoIoResult probe_submit(MeoIoBackend *backend, unsigned char value,
                                   uint64_t *id, MeoOwner *guard) {
    int signal = backend == &readiness;
    unsigned long code;
    MeoIoResult result = meo_io_submit_code(backend, signal ? NULL : &value, !signal, !signal, id, guard, &code);
    if (code != (result == MEO_IO_REJECTED ? 4321ul : 0ul)) abort();
    if (result == MEO_IO_NOMEM) {
        fputs("MEO operation allocation failed\n", stderr);
        meo_cleanup_and_exit();
    }
    return result;
}

void meo_probe_backend_park(void) {
    MeoOwner guard;
    uint64_t id;
    if (probe_submit(&immediate, 23, &id, &guard) != MEO_IO_ACCEPTED) abort();
    meo_io_wait_ready(id, UINT64_MAX);
    abort();
}

/* Exercise the actual locked scheduler without relying on worker timing.
   The three identities are opaque and never submitted to a provider. */
static void probe_fair_dispatch(void) {
    MeoIoPool pool = {0};
    MeoIoOperation jobs[10] = {0};
    static MeoIsolate owners[3];
    int owner[] = {0,0,0,0,1,1,2,2,0,1};
    int order[] = {0,5,6,2,9,7,8};
    meo_lock();
    for (int i = 0; i < 10; ++i) {
        jobs[i].owner = &owners[owner[i]];
        if (i < 8) meo_io_enqueue_locked(&pool, &jobs[i]);
    }
    /* Cancel a middle job, a tail and another isolate's first job. */
    if (!meo_io_remove_locked(&pool, &jobs[1], 0) ||
        !meo_io_remove_locked(&pool, &jobs[3], 0) ||
        !meo_io_remove_locked(&pool, &jobs[4], 0)) abort();
    for (size_t i = 0; i < sizeof order / sizeof *order; ++i) {
        MeoIoOperation *op = &jobs[order[i]];
        if (pool.head != op || !meo_io_remove_locked(&pool, op, 1) ||
            op->queued_next || op->queue_tail || op->next_owner ||
            meo_io_remove_locked(&pool, op, 0)) abort();
        if (!i) {
            meo_io_enqueue_locked(&pool, &jobs[8]);
            meo_io_enqueue_locked(&pool, &jobs[9]);
        }
    }
    if (pool.head || pool.tail) abort();

    /* Keep one isolate saturated while peers repeatedly empty and rejoin.
       Reuse only detached records. No peer may lose a turn to the backlog. */
    for (int i = 0; i < 4; ++i) meo_io_enqueue_locked(&pool, &jobs[i]);
    for (int round = 0; round < 256; ++round) {
        meo_io_enqueue_locked(&pool, &jobs[4]);
        meo_io_enqueue_locked(&pool, &jobs[6]);
        MeoIoOperation *turns[] = {&jobs[round % 4], &jobs[4], &jobs[6]};
        for (int i = 0; i < 3; ++i) {
            if (pool.head != turns[i] || !meo_io_remove_locked(&pool, turns[i], 1)) abort();
            if (!i) meo_io_enqueue_locked(&pool, turns[i]);
        }
    }
    for (int i = 0; i < 4; ++i)
        if (pool.head != &jobs[i] || !meo_io_remove_locked(&pool, &jobs[i], 0)) abort();
    if (pool.head || pool.tail) abort();
    meo_unlock();
}

void meo_probe_backend_cases(void) {
    probe_fair_dispatch();
    /* Owner loss must request cancellation before the child unwinds. */
    if (inline_acks != 1 || deferred.id || immediate.pending) abort();
    MeoOwner guard, queued, excess;
    uint64_t id, next, rejected;
    size_t written = 0;
    unsigned char out = 0;
#ifdef MEO_IO_LIMIT_PROBE
    /* A cancelled request still holds all four bytes until final access. */
    unsigned char *data;
    id = meo_io_begin(4, &data);
    if (!id) {
        fputs("MEO operation allocation failed\n", stderr);
        meo_cleanup_and_exit();
    }
    unsigned before = attempts;
    meo_io_cancel(&id);
    if (meo_io_stage(meo_heap, 0, 0, 1, "unexpected allocation") ||
        meo_io_requests != 1 || meo_io_buffer_bytes != 4 ||
        probe_submit(&immediate, 41, &rejected, &guard) != MEO_IO_BUSY || rejected) abort();
    data[3] = 1;
    if (meo_io_finish(id, 4, 0) != MEO_IO_DISCARDED || meo_io_requests || meo_io_buffer_bytes ||
        attempts != before) abort();
    /* Unread completion and pending watch occupy both slots across providers. */
    if (probe_submit(&immediate, 41, &id, &guard) != MEO_IO_ACCEPTED ||
        probe_submit(&readiness, 0, &next, &queued) != MEO_IO_ACCEPTED ||
        probe_submit(&blocking, 12, &rejected, &excess) != MEO_IO_BUSY || rejected ||
        meo_io_complete(&readiness, next, 0, 0) != MEO_IO_EARLY) abort();
    watch_id = 0;
    meo_release_owner();
    meo_release_owner();
    if (meo_io_requests || meo_io_buffer_bytes) abort();
#endif
    if (meo_io_submit(&readiness, NULL, 0, 1, &id, &guard) != MEO_IO_INVALID || id ||
        probe_submit(&immediate, 0, &id, &guard) != MEO_IO_REJECTED || id) abort();
    if (probe_submit(&immediate, 41, &id, &guard) != MEO_IO_ACCEPTED ||
        meo_io_await(id, UINT64_MAX, &out, 1, &written) != MEO_IO_COMMITTED ||
        out != 42 || written != 1 || meo_io_complete(&immediate, id, 1, 0) != MEO_IO_STALE) abort();
    meo_release_owner();

    /* Cancellation can synchronously publish a terminal notice. */
    if (probe_submit(&immediate, 23, &id, &guard) != MEO_IO_ACCEPTED) abort();
    unsigned cleanup_start = attempts;
    errno = 456;
    meo_release_owner();
    if (attempts != cleanup_start || errno != 456 || inline_acks != 2 || deferred.id || meo_io_receive(id, &out, 1, &written) != MEO_IO_GONE ||
        out != 42 || written != 1) abort();

    if (probe_submit(&readiness, 0, &id, &guard) != MEO_IO_ACCEPTED ||
        meo_io_receive(id, NULL, 0, &written) != MEO_IO_WAIT ||
        meo_io_complete(&immediate, id, 0, 0) != MEO_IO_STALE ||
        meo_io_complete(&readiness, id, 0, 0) != MEO_IO_NOTIFY ||
        meo_io_receive(id, NULL, 0, &written) != MEO_IO_COMMITTED || written) abort();
    watch_id = 0;
    meo_release_owner();

    unsigned long code;
    if (probe_submit(&blocking, 99, &id, &guard) != MEO_IO_ACCEPTED ||
        !meo_io_wait_ready(id, UINT64_MAX) ||
        meo_io_receive_code(id, &out, 1, &written, &code) != MEO_IO_FAILED ||
        code != 1234 || out != 42 || written) abort();
    meo_release_owner();
    if (probe_submit(&blocking, 12, &id, &guard) != MEO_IO_ACCEPTED ||
        meo_io_await(id, UINT64_MAX, &out, 1, &written) != MEO_IO_COMMITTED ||
        out != 13 || written != 1) abort();
    meo_release_owner();
    if (probe_submit(&blocking, 7, &id, &guard) != MEO_IO_ACCEPTED) abort();
    meo_lock();
    while (running_id != id) meo_wait();
    meo_unlock();
    if (probe_submit(&blocking, 8, &next, &queued) != MEO_IO_ACCEPTED ||
        probe_submit(&blocking, 9, &rejected, &excess) != MEO_IO_BUSY || rejected) abort();
    meo_lock();
    check_blocking_charges_locked(2);
    if (blocking.pool.started != 1 || !blocking.pool.head ||
        blocking.pool.head->id != next || blocking.pool.head != blocking.pool.tail) abort();
    meo_unlock();
    if (meo_io_await(next, meo_deadline_after(0), &out, 1, &written) != MEO_IO_TIMEOUT ||
        meo_io_complete(&blocking, next, 0, 0) != MEO_IO_STALE) abort();
    meo_release_owner();
    meo_lock();
    check_blocking_charges_locked(1);
    if (blocking.pool.head || blocking.pool.tail || work_calls != (getenv("MEO_PROBE_SKIP_WORK") ? 2 : 3)) abort();
    meo_unlock();
    if (meo_io_await(id, meo_deadline_after(0), &out, 1, &written) != MEO_IO_TIMEOUT ||
        !wake_worker || meo_io_receive(id, &out, 1, &written) != MEO_IO_GONE) abort();
    meo_release_owner(); /* Only the worker may acknowledge running work. */

    if (probe_submit(&readiness, 0, &id, &guard) != MEO_IO_ACCEPTED ||
        meo_io_await(id, meo_millis(), NULL, 0, &written) != MEO_IO_TIMEOUT ||
        cancels != 1 || readiness.pending != 1) abort();
    meo_release_owner();
    meo_io_cancel(&id);
    if (cancels != 1) abort();
}
