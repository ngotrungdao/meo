/* Only native data crosses the worker boundary. A return acknowledges
   all access, including after the initiating task has stopped waiting. */
typedef struct VoLibraryJob VoLibraryJob;
typedef int64_t (*VoLibraryWork)(VoLibraryJob *, uint8_t *);
struct VoLibraryJob {
    VoIoOperation io;
    VoLibraryWork work;
    int (*poll)(void *);
    int64_t length, error_size, result;
    VoIoLease leases[];
};

static uint8_t *vo_library_data(VoLibraryJob *job) {
    return (uint8_t *)(job->leases + job->io.lease_count);
}

static int vo_library_poll(void *context) {
    VoLibraryJob *job = (VoLibraryJob *)((char *)context - offsetof(VoLibraryJob, poll));
    return vo_io_active(&job->io);
}

static void vo_library_run(VoIoOperation *op) {
    VoLibraryJob *job = (VoLibraryJob *)op;
    job->result = job->work(job, vo_library_data(job));
    vo_io_publish(op->backend, op->id, 0, 0, 0);
}

static VoThread vo_library_threads[3];
static VoIoBackend vo_library_backend = {
    .name = "library", .mode = VO_IO_BLOCKING, .limit = VO4_IO_REQUESTS,
    .header = sizeof(VoLibraryJob),
    .pool = {.threads = vo_library_threads, .limit = 3, .reserve = 1, .run = vo_library_run}
};

/* Bind only before submission. Abandonment retires the already attached
   prefix, including when allocation of a later lifetime fails. */
static VoIoResult vo_library_bind(VoLibraryJob *job, VoNativeResource *resource) {
    VoIoLifetime *life;
    VoIoResult status = vo_io_prepare_resource(resource, &life);
    if (status != VO_IO_ACCEPTED) return status;
    vo_lock();
    resource->lifetime = life;
    if (life->pending) status = VO_IO_BUSY;
    else {
        ++life->pending;
        job->leases[job->io.lease_count++] = (VoIoLease){life, resource->handle};
    }
    vo_unlock();
    return status;
}

static int64_t vo_library_wait(VoNativeBuffer *buffer, VoLibraryWork work,
                               VoNativeResource **owners, size_t count, VoNativeBuffer *errors, int64_t ms) {
    vo_task_prepare_wait();
    if (ms < -1 || !buffer || buffer->length > INT64_MAX || buffer == errors ||
        (errors && (errors->length < 4 || errors->length > INT64_MAX))) return -4;
    if (!ms) return -2;
    uint64_t deadline = ms < 0 ? UINT64_MAX : vo_deadline_after((uint64_t)ms);
    size_t length = buffer->length, extra = errors ? errors->length : 0;
    if (extra > SIZE_MAX - length || count > (SIZE_MAX - length - extra) / sizeof(VoIoLease)) return -4;
    size_t bytes = length + extra + count * sizeof(VoIoLease);
    VoIoDestination dst, diagnostic;
    VoOwner weak, error_weak, guard;
    if (length && !vo_io_capture(&dst, &weak, buffer, 0, length)) return -4;
    if (errors && !vo_io_capture(&diagnostic, &error_weak, errors, 0, extra)) {
        if (length) vo_release_owner();
        return -4;
    }
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(&vo_library_backend, bytes, NULL, &op);
    VoLibraryJob *job = (VoLibraryJob *)op;
    if (op) {
        op->leases = job->leases;
        for (size_t i = 0; i < count; ++i) {
            status = vo_library_bind(job, owners[i]);
            if (status != VO_IO_ACCEPTED) {
                vo_io_abandon(op->id);
                op = NULL;
                break;
            }
        }
    }
    if (!op) {
        if (errors) vo_release_owner();
        if (length) vo_release_owner();
        vo_co_checkpoint();
        if (status == VO_IO_NOMEM) vo_out_of_memory("VO4 operation allocation failed\n");
        return status == VO_IO_BUSY ? -1 : status == VO_IO_CLOSED ? -3 : -4;
    }
    job->work = work;
    job->poll = vo_library_poll;
    job->length = (int64_t)length;
    job->error_size = (int64_t)extra;
    /* Admission zeroes the error area. Never copy managed pointers to a worker. */
    if (!vo_io_copy(vo_library_data(job), length, buffer->bytes, length)) abort();
    status = vo_io_run_scoped(&op, &guard, deadline, errors);
    int64_t result = status == VO_IO_TIMEOUT ? -2 : status == VO_IO_GONE ? -3 : -5;
    if (op) {
        job = (VoLibraryJob *)op;
        result = job->result;
        if (result > job->length || (result < 0 && result >= -5)) result = -4;
        if (result > 0 && !vo_io_copy(vo_io_resolve(&dst), length, vo_library_data(job), (size_t)result))
            result = -3;
        if (result <= -6 && errors &&
            !vo_io_copy(vo_io_resolve(&diagnostic), extra, vo_library_data(job) + length, extra))
            result = -3;
        vo_release_owner();
    }
    if (errors) vo_release_owner();
    if (length) vo_release_owner();
    vo_co_checkpoint();
    return result;
}
