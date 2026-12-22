static uint64_t io_request;
static unsigned char *io_buffer;
static int io_shutdown_case;
static int io_detached;
static int io_drained;

static uint64_t io_start(unsigned char **buffer) {
    uint64_t id = vo_io_begin(4, buffer);
    if (!id) {
        fputs("VO4 operation allocation failed\n", stderr);
        vo_cleanup_and_exit();
    }
    return id;
}

static void io_check_empty(void) {
    /* Live isolates retain their empty counters until detach. Shutdown
       still requires a completely empty I/O heap. */
    if (vo_io_pending || (!vo_isolate && vo_io_heap.bytes) || vo_io_waits ||
        vo_io_requests || vo_io_buffer_bytes)
        abort();
}

static int io_handles[5], io_released[5];
static VoIsolate *io_owner, *io_child;

static void io_release_handle(void *token) {
    int *handle = token;
    if (vo_isolate != (handle == &io_handles[4] ? io_child : io_owner)) abort();
    if (++io_released[handle - io_handles] != 1) abort();
    /* Release must not run under the scheduler lock. */
    vo_lock();
    vo_unlock();
}

static void io_admission_failure(void) {
    fputs("VO4 operation allocation failed\n", stderr);
    vo_cleanup_and_exit();
}

static void io_lifetime_cases(void) {
    io_owner = vo_isolate;
    VoOwner owner;
    VoNativeResource *resource = vo_native_resource_new(&owner, io_release_handle);
    vo_native_resource_acquire(resource, &io_handles[0]);
    unsigned char *a, *b, *none;
    void *handle;
    uint64_t first = vo_native_resource_begin_io(resource, 1, &a, &handle);
    if (!first) io_admission_failure();
    if (handle != &io_handles[0]) abort();
    uint64_t second = vo_native_resource_begin_io(resource, 1, &b, &handle);
    if (!second) {
        vo_io_cancel(&first);
        vo_io_finish(first, 0, 1);
        io_admission_failure();
    }
    if (!vo_io_resource_busy(resource)) abort();
    *b = 12;
    if (vo_io_finish(second, 1, 0) != VO_IO_EARLY) abort();
    uint64_t epoch = resource->view_epoch;
    vo_native_resource_close(resource);
    vo_native_resource_close(resource);
    uint64_t closed;
    if (resource->handle || epoch == resource->view_epoch || io_released[0] ||
        vo_native_resource_admit(resource, 1, &none, &handle, &closed) != VO_IO_CLOSED ||
        closed || handle || none) abort();
    vo_native_resource_acquire(resource, &io_handles[1]);
    vo_release_owner();
    if (io_released[0] || !io_released[1]) abort();
    unsigned char out = 99;
    size_t written = 3;
    if (vo_io_finish(second, 1, 0) != VO_IO_STALE ||
        vo_io_receive(second, &out, 1, &written) != VO_IO_GONE || out != 99 || written != 3) abort();
    vo_io_cancel(&second);
    vo_io_drain_releases();
    if (io_released[0]) abort();
    vo_io_cancel(&first);
    *a = 7;
    if (vo_io_finish(first, 1, 0) != VO_IO_DISCARDED ||
        vo_io_finish(first, 1, 0) != VO_IO_STALE || io_released[0]) abort();
    vo_io_drain_releases();
    if (io_released[0] != 1 || vo_isolate->retiring) abort();
    io_check_empty();
}

/* A separate result shape exercises ownership independent of file I/O. */
typedef struct {
    VoIoOperation io;
    int result;
} ProbeJob;

static unsigned io_disposals;

static void io_dispose(VoIoOperation *op) {
    if (op->capacity || !op->id) abort();
    ++io_disposals;
}

static void io_storage_cases(void) {
    static VoIoBackend storage = {
        .name = "probe", .mode = VO_IO_BLOCKING, .limit = 1,
        .header = sizeof(ProbeJob), .dispose = io_dispose
    };
    vo_lock();
    vo_io_install(&storage);
    vo_unlock();
    VoIoOperation *op;
    if (vo_io_admit(&storage, SIZE_MAX, NULL, &op) != VO_IO_INVALID || op) abort();
    for (int i = 0; i < 6; ++i) {
        if (vo_io_admit(&storage, 8, NULL, &op) != VO_IO_ACCEPTED) io_admission_failure();
        uint64_t id = op->id;
        if (vo_io_finish(id, 0, 0) != VO_IO_STALE) abort();
        unsigned before = io_disposals;
        if (i == 0) {
            vo_io_abandon(id); /* Rejected before the backend took access. */
        } else if (i == 1) {
            vo_lock();
            vo_io_enqueue_locked(&storage.pool, op);
            vo_unlock();
            vo_io_cancel(&id);
        } else if (i == 2) {
            vo_io_cancel(&id);
            if (io_disposals != before || vo_io_complete(&storage, id, 0, 0) != VO_IO_DISCARDED) abort();
        } else {
            if (vo_io_complete(&storage, id, i == 5, 0) != VO_IO_EARLY) abort();
            unsigned char out = 9;
            size_t written = 5;
            if (vo_io_receive(id, &out, 1, &written) != VO_IO_GONE || out != 9 || written != 5)
                abort();
            if (i == 3) {
                vo_io_cancel(&id);
            } else {
                VoIoOperation *claimed;
                VoIoResult result = vo_io_claim(id, &storage, &claimed);
                if (claimed != op || result != (i == 5 ? VO_IO_INVALID : VO_IO_COMMITTED)) abort();
                vo_io_cancel(&id);
                if (io_disposals != before) abort();
                vo_io_free(claimed);
            }
        }
        vo_io_abandon(id);
        if (io_disposals != before + 1 || vo_io_complete(&storage, id, 0, 1) != VO_IO_STALE) abort();
        io_check_empty();
    }
}

/* Exercise the production transfer gates with an unread native result.
   The scope guard discards it on fatal unwind before either wrapper dies. */
static void io_busy_move(const char *mode) {
    VoOwner dst, src, guard;
    io_owner = vo_isolate;
    VoNativeResource *to = vo_native_resource_new(&dst, io_release_handle);
    VoNativeResource *from = vo_native_resource_new(&src, io_release_handle);
    vo_native_resource_acquire(to, &io_handles[1]);
    vo_native_resource_acquire(from, &io_handles[0]);
    unsigned char *bytes;
    void *handle;
    uint64_t id = vo_native_resource_begin_io(from, 1, &bytes, &handle);
    if (!id || vo_io_finish(id, 1, 0) != VO_IO_EARLY) abort();
    vo_track_value(&guard, &id, vo_io_cancel, NULL);
    if (!strcmp(mode, "local")) vo_native_resource_move_local(&src, &dst);
    else {
        VoObject *slot = NULL;
        vo_native_resource_local_to_field(&src, dst.object, &slot, NULL);
    }
    abort();
}

void vo_probe_io_cases(void) {
    const char *move = getenv("VO4_PROBE_BUSY_MOVE");
    if (move) io_busy_move(move);
    io_storage_cases();
    io_lifetime_cases();
    unsigned char *buffer;
    unsigned char out[4] = {0};
    size_t written = 99;
    uint64_t first = io_start(&buffer);
    memcpy(buffer, "test", 4);
    if (vo_io_finish(first, 4, 0) != VO_IO_EARLY ||
        vo_io_finish(first, 0, 1) != VO_IO_STALE ||
        vo_io_await(first, UINT64_MAX, out, sizeof(out), &written) != VO_IO_COMMITTED ||
        written != 4 || memcmp(out, "test", 4))
        abort();
    vo_io_cancel(&first);
    io_check_empty();

    /* A short result updates only its prefix. Invalid outputs commit nothing. */
    for (int i = 0; i < 3; ++i) {
        uint64_t partial = io_start(&buffer);
        memcpy(buffer, "abcd", 4);
        if (vo_io_finish(partial, 2, 0) != VO_IO_EARLY ||
            vo_io_receive(partial, i == 1 ? NULL : out, sizeof(out), i == 2 ? NULL : &written)
                != (i ? VO_IO_INVALID : VO_IO_COMMITTED) ||
            written != (i ? 4 : 2) || memcmp(out, i ? "test" : "abst", 4)) abort();
        memcpy(out, "test", 4);
        written = 4;
        io_check_empty();
    }

    uint64_t id = io_start(&buffer);
    if (vo_io_finish(first, 0, 0) != VO_IO_STALE ||
        vo_io_receive(id, out, sizeof(out), &written) != VO_IO_WAIT ||
        vo_io_finish(id, 0, 0) != VO_IO_NOTIFY)
        abort();
    vo_io_cancel(&id);
    if (vo_io_receive(id, out, sizeof(out), &written) != VO_IO_GONE)
        abort();
    io_check_empty();

    id = io_start(&buffer);
    vo_io_cancel(&id);
    buffer[0] = 42;
    if (vo_io_finish(id, 1, 0) != VO_IO_DISCARDED ||
        vo_io_finish(id, 1, 0) != VO_IO_STALE)
        abort();
    io_check_empty();

    for (int i = 0; i < 3; ++i) {
        id = io_start(&buffer);
        if (vo_io_finish(id, i == 1 ? 5 : 4, i == 0) != VO_IO_EARLY ||
            vo_io_receive(id, out, i == 2 ? 3 : 4, &written) != (i ? VO_IO_INVALID : VO_IO_FAILED) ||
            written != 4 || memcmp(out, "test", 4))
            abort();
        io_check_empty();
    }
}

static void io_submit(uint64_t id, unsigned char *buffer, int shutdown) {
    vo_lock();
    if (io_request)
        abort();
    io_request = id;
    io_buffer = buffer;
    io_shutdown_case = shutdown;
    vo_signal();
    vo_unlock();
}

void vo_probe_io_backend(void) {
    for (;;) {
        vo_lock();
        while (!io_request && !vo_isolate_stopping())
            vo_wait();
        uint64_t id = io_request;
        unsigned char *buffer = io_buffer;
        int shutdown = io_shutdown_case;
        while (shutdown && (!io_detached || !__atomic_load_n(&vo_shutdown_requested, __ATOMIC_ACQUIRE)))
            vo_wait();
        vo_unlock();
        if (!id)
            return;
        /* The backend may complete by ID, never deliver or cancel for its caller. */
        unsigned char foreign = 0;
        size_t size = 0;
        if (vo_io_receive(id, &foreign, 1, &size) != VO_IO_GONE) abort();
        vo_io_cancel(&id);
        buffer[0] = 7;
        VoIoNotice notice = vo_io_finish(id, 1, 0);
        if ((notice != VO_IO_DISCARDED && notice != VO_IO_NOTIFY) ||
            vo_io_finish(id, 1, 0) != VO_IO_STALE)
            abort();
        if (shutdown) {
            if (notice != VO_IO_DISCARDED)
                abort();
            io_check_empty();
            io_drained = 1;
            return;
        }
        vo_lock();
        io_request = 0;
        vo_signal();
        vo_unlock();
    }
}

void vo_probe_io_race(void) {
    VoOwner owner;
    VoNativeResource *resource = vo_native_resource_new(&owner, io_release_handle);
    vo_native_resource_acquire(resource, &io_handles[3]);
    for (int i = 0; i < 32; ++i) {
        unsigned char *buffer, out = 0;
        size_t written = 0;
        void *handle;
        uint64_t id = vo_native_resource_begin_io(resource, 4, &buffer, &handle);
        if (!id) io_admission_failure();
        if (handle != &io_handles[3]) abort();
        if (vo_io_receive(id, &out, 1, &written) != VO_IO_WAIT)
            abort();
        io_submit(id, buffer, 0);
        VoIoResult result;
        if (i % 2) {
            vo_io_cancel(&id);
            result = vo_io_receive(id, &out, 1, &written);
        } else {
            VoOwner guard;
            vo_track_value(&guard, &id, vo_io_cancel, NULL);
            result = vo_io_await(id, UINT64_MAX, &out, 1, &written);
            vo_release_owner();
        }
        vo_lock();
        while (io_request)
            vo_wait();
        vo_unlock();
        if (i % 2 ? (result != VO_IO_GONE || out || written) :
                    (result != VO_IO_COMMITTED || out != 7 || written != 1))
            abort();
        io_check_empty();
    }
    if (vo_io_resource_busy(resource)) abort();
    vo_release_owner();
    if (io_released[3] != 1) abort();
}

/* The final notification queues release immediately before the child exits.
   Its parent must not observe completion before the child's queue drains. */
void vo_probe_io_retiring_child(void) {
    io_child = vo_isolate;
    VoOwner owner;
    VoNativeResource *resource = (VoNativeResource *)vo_allocate_object(&vo_native_resource_type);
    if (!resource) io_admission_failure();
    vo_track_owner(&owner, (VoObject *)resource);
    resource->release = io_release_handle;
    vo_native_resource_acquire(resource, &io_handles[4]);
    unsigned char *buffer;
    void *handle;
    uint64_t id = vo_native_resource_begin_io(resource, 1, &buffer, &handle);
    if (!id) io_admission_failure();
    vo_release_owner();
    *buffer = 42;
    if (vo_io_finish(id, 1, 0) != VO_IO_DISCARDED || io_released[4]) abort();
}

static void io_detach(void *slot) {
    vo_io_cancel(slot);
    vo_lock();
    io_detached = 1;
    vo_signal();
    vo_unlock();
}

void vo_probe_io_park(void) {
    unsigned char *buffer, out = 0;
    size_t written = 0;
    VoOwner owner, guard;
    /* This child is cancelled without await. Route setup OOM through the
       probe's fatal admission path instead of leaving an unobserved throw. */
    VoNativeResource *resource = (VoNativeResource *)vo_allocate_object(&vo_native_resource_type);
    if (!resource) io_admission_failure();
    vo_track_owner(&owner, (VoObject *)resource);
    resource->release = io_release_handle;
    vo_native_resource_acquire(resource, &io_handles[2]);
    void *handle;
    uint64_t id = vo_native_resource_begin_io(resource, 4, &buffer, &handle);
    if (!id) io_admission_failure();
    vo_track_value(&guard, &id, io_detach, NULL);
    if (vo_io_receive(id, &out, 1, &written) != VO_IO_WAIT)
        abort();
    io_submit(id, buffer, 1);
    vo_io_await(id, UINT64_MAX, &out, 1, &written);
    abort();
}

void vo_probe_io_delay(int64_t ms) {
    unsigned before = vo_io_timed_sleeps;
    for (int attempt = 0; attempt < 3; ++attempt) {
        uint64_t end = vo_millis() + ms;
        if (vo_io_await(0, end, NULL, 0, NULL) != VO_IO_TIMEOUT || vo_millis() < end)
            abort();
        if (vo_io_timed_sleeps != before)
            return;
    }
    abort();
}

void vo_probe_io_timeout(void) {
    unsigned char *buffer, out = 11;
    size_t written = 12;
    uint64_t id = io_start(&buffer);
    VoOwner guard;
    vo_track_value(&guard, &id, vo_io_cancel, NULL);
    uint64_t end = vo_millis() + 5;
    if (vo_io_await(id, end, &out, 1, &written) != VO_IO_TIMEOUT ||
        vo_millis() < end || out != 11 || written != 12)
        abort();
    vo_release_owner();
    buffer[0] = 1;
    if (vo_io_finish(id, 1, 0) != VO_IO_DISCARDED)
        abort();
    io_check_empty();
}

static VO4_RUNTIME_THREAD_LOCAL uint64_t local_request;
static VO4_RUNTIME_THREAD_LOCAL unsigned char *local_buffer;

static VO4_RUNTIME_THREAD_LOCAL uint64_t publish_on_park;

static void vo_probe_before_park(uint64_t id) {
    if (!id || publish_on_park != id) return;
    publish_on_park = 0;
    if (vo_io_finish(id, 1, 0) != VO_IO_NOTIFY) abort();
}

void vo_probe_scheduler(void) {
    VoTask *task = vo_current;
    VoIsolate *job = vo_isolate;
    uint64_t *worker = &publish_on_park;
    if (vo_deadline_after(UINT64_MAX) != UINT64_MAX - 1) abort();
    for (int early = 0; early < 2; ++early) {
        unsigned char *buffer, out = 0;
        size_t written = 0;
        uint64_t id = io_start(&buffer);
        VoOwner guard;
        vo_track_value(&guard, &id, vo_io_cancel, NULL);
        buffer[0] = 42;
        if (early) {
            if (vo_io_finish(id, 1, 0) != VO_IO_EARLY) abort();
        } else {
            publish_on_park = id;
        }
        if (vo_io_await(id, vo_deadline_after(0), &out, 1, &written) != VO_IO_COMMITTED ||
            out != 42 || written != 1 || vo_current != task || vo_isolate != job ||
            worker != &publish_on_park || publish_on_park || task->io_wait) abort();
        vo_release_owner();
        io_check_empty();
    }
}

void vo_probe_io_wait(void) {
    unsigned char out = 0;
    size_t written = 0;
    VoOwner guard;
    local_request = io_start(&local_buffer);
    vo_track_value(&guard, &local_request, vo_io_cancel, NULL);
    if (vo_io_await(local_request, vo_millis() + 60000, &out, 1, &written) != VO_IO_COMMITTED ||
        out != 42 || written != 1)
        abort();
    vo_release_owner();
    io_check_empty();
}

void vo_probe_io_complete(void) {
    if (!vo_io_waits || vo_io_waits->id != local_request)
        abort();
    local_buffer[0] = 42;
    if (vo_io_finish(local_request, 1, 0) != VO_IO_NOTIFY)
        abort();
}
