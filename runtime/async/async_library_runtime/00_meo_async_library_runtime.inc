/* Only native data crosses the worker boundary. A return acknowledges
   all access, including after the initiating task has stopped waiting. */
typedef struct MeoLibraryJob MeoLibraryJob;
typedef int64_t (*MeoLibraryWork)(MeoLibraryJob *, uint8_t *);
struct MeoLibraryJob {
    MeoIoOperation io;
    MeoLibraryWork work;
    int (*poll)(void *);
    int64_t length, error_size, result;
    MeoIoLease leases[];
};

static uint8_t *meo_library_data(MeoLibraryJob *job) {
    return (uint8_t *)(job->leases + job->io.lease_count);
}

static int meo_library_poll(void *context) {
    MeoLibraryJob *job = (MeoLibraryJob *)((char *)context - offsetof(MeoLibraryJob, poll));
    return meo_io_active(&job->io);
}

static void meo_library_run(MeoIoOperation *op) {
    MeoLibraryJob *job = (MeoLibraryJob *)op;
    job->result = job->work(job, meo_library_data(job));
    meo_io_publish(op->backend, op->id, 0, 0, 0);
}

static MeoThread meo_library_threads[3];
static MeoIoBackend meo_library_backend = {
    .name = "library", .mode = MEO_IO_BLOCKING, .limit = MEO_IO_REQUESTS,
    .header = sizeof(MeoLibraryJob),
    .pool = {.threads = meo_library_threads, .limit = 3, .reserve = 1, .run = meo_library_run}
};

/* Only the caller sees this snapshot. Check both the field and generation:
   a transfer preserves the wrapper, while reopening can reuse its address. */
typedef struct {
    MeoWeakControl *weak;
    uint64_t epoch;
} MeoLibraryField;

static MeoLibraryField meo_library_observe(MeoObject *slot) {
    MeoNativeResource *resource = (MeoNativeResource *)slot;
    if (!resource || !resource->handle) return (MeoLibraryField){0};
    return (MeoLibraryField){meo_weak_from_owner(slot), resource->view_epoch};
}

static MeoNativeResource *meo_library_resolve(MeoLibraryField field, MeoObject *slot) {
    MeoNativeResource *resource = meo_resource_target(field.weak, field.epoch);
    return (MeoObject *)resource == slot ? resource : NULL;
}

/* Bind only before submission. Abandonment retires the already attached
   prefix, including when allocation of a later lifetime fails. */
static MeoIoResult meo_library_bind(MeoLibraryJob *job, MeoNativeResource *resource) {
    MeoIoLifetime *life;
    MeoIoResult status = meo_io_prepare_resource(resource, &life);
    if (status != MEO_IO_ACCEPTED) return status;
    meo_lock();
    resource->lifetime = life;
    if (life->pending) status = MEO_IO_BUSY;
    else {
        ++life->pending;
        job->leases[job->io.lease_count++] = (MeoIoLease){life, resource->handle};
    }
    meo_unlock();
    return status;
}

static int64_t meo_library_wait(MeoNativeBuffer *buffer, MeoLibraryWork work,
                               MeoNativeResource **owners, size_t count, MeoNativeBuffer *errors, int64_t ms) {
    meo_task_prepare_wait();
    if (ms < -1 || !buffer || buffer->length > INT64_MAX || buffer == errors ||
        (errors && (errors->length < 4 || errors->length > INT64_MAX))) return -4;
    if (!ms) return -2;
    for (size_t i = 0; i < count; ++i)
        if (!owners[i]) return -3;
    uint64_t deadline = ms < 0 ? UINT64_MAX : meo_deadline_after((uint64_t)ms);
    size_t length = buffer->length, extra = errors ? errors->length : 0;
    if (extra > SIZE_MAX - length || count > (SIZE_MAX - length - extra) / sizeof(MeoIoLease)) return -4;
    size_t bytes = length + extra + count * sizeof(MeoIoLease);
    MeoIoDestination dst, diagnostic;
    MeoOwner weak, error_weak, guard;
    if (length && !meo_io_capture(&dst, &weak, buffer, 0, length)) return -4;
    if (errors && !meo_io_capture(&diagnostic, &error_weak, errors, 0, extra)) {
        if (length) meo_release_owner();
        return -4;
    }
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(&meo_library_backend, bytes, NULL, &op);
    MeoLibraryJob *job = (MeoLibraryJob *)op;
    if (op) {
        op->leases = job->leases;
        for (size_t i = 0; i < count; ++i) {
            status = meo_library_bind(job, owners[i]);
            if (status != MEO_IO_ACCEPTED) {
                meo_io_abandon(op->id);
                op = NULL;
                break;
            }
        }
    }
    if (!op) {
        if (errors) meo_release_owner();
        if (length) meo_release_owner();
        meo_co_checkpoint();
        if (status == MEO_IO_NOMEM) meo_out_of_memory("MEO operation allocation failed\n");
        return status == MEO_IO_BUSY ? -1 : status == MEO_IO_CLOSED ? -3 : -4;
    }
    job->work = work;
    job->poll = meo_library_poll;
    job->length = (int64_t)length;
    job->error_size = (int64_t)extra;
    /* Admission zeroes the error area. Never copy managed pointers to a worker. */
    if (!meo_io_copy(meo_library_data(job), length, buffer->bytes, length)) abort();
    status = meo_io_run_scoped(&op, &guard, deadline, errors);
    int64_t result = status == MEO_IO_TIMEOUT ? -2 : status == MEO_IO_GONE ? -3 : -5;
    if (op) {
        job = (MeoLibraryJob *)op;
        result = job->result;
        if (result > job->length || (result < 0 && result >= -5)) result = -4;
        if (result > 0 && !meo_io_copy(meo_io_resolve(&dst), length, meo_library_data(job), (size_t)result))
            result = -3;
        if (result <= -6 && errors &&
            !meo_io_copy(meo_io_resolve(&diagnostic), extra, meo_library_data(job) + length, extra))
            result = -3;
        meo_release_owner();
    }
    if (errors) meo_release_owner();
    if (length) meo_release_owner();
    meo_co_checkpoint();
    return result;
}
