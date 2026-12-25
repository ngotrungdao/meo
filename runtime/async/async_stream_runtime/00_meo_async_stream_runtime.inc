/* Variable-length package worker results. No managed pointers on workers. */
#ifndef MEO_STREAM_WORKERS
#define MEO_STREAM_WORKERS 3
#define MEO_STREAM_RESERVE 1
#else
#define MEO_STREAM_RESERVE 0
#endif
#ifndef MEO_STREAM_REQUESTS
#define MEO_STREAM_REQUESTS 64
#endif
#ifndef MEO_STREAM_BYTES
#define MEO_STREAM_BYTES (16 * 1024 * 1024)
#endif
#if MEO_STREAM_WORKERS < 1 || MEO_STREAM_REQUESTS < 1 || MEO_STREAM_BYTES < 1 || MEO_STREAM_BYTES > SIZE_MAX
#error Invalid stream worker limits
#endif
typedef int64_t (*MeoStreamWork)(uint8_t *, int64_t, void *);
typedef struct {
    MeoIoOperation io;
    MeoStreamWork work;
    int (*append)(void *, const void *, size_t);
    unsigned char *bytes;
    size_t input, output, capacity;
    int64_t status;
    int oom;
    unsigned char data[];
} MeoStreamJob;

static void meo_stream_dispose(MeoIoOperation *op) {
    meo_heap_free(((MeoStreamJob *)op)->bytes);
}

/* Grow on the worker or transfer to the receiving heap after claim.
   Reserve before realloc. On failure the original charge and pointer survive. */
static int meo_stream_resize(MeoStreamJob *job, size_t size) {
    if (!job->bytes) {
        job->bytes = meo_heap_allocate(size, 0);
        return job->bytes != NULL;
    }
    if (size > SIZE_MAX - sizeof(MeoCharge)) return 0;
    MeoCharge *entry = (MeoCharge *)job->bytes - 1;
    MeoHeap *from = entry->charge.heap;
    size_t old = entry->charge.bytes, total = size + sizeof(MeoCharge);
    size_t growth = total > old ? total - old : 0;
    size_t reserve = from == meo_heap ? growth : total;
    if (!meo_heap_reserve(meo_heap, MEO_ISOLATE_HEAP_BYTES, reserve)) return 0;
    if (meo_heap_reserve(&meo_process_heap, MEO_PROCESS_HEAP_BYTES, growth)) {
        if (total != old) entry = realloc(entry, total);
        if (entry) {
            if (from != meo_heap) meo_heap_refund(from, old);
            else if (old > total) meo_heap_refund(from, old - total);
            if (old > total) meo_heap_refund(&meo_process_heap, old - total);
            entry->charge.heap = meo_heap;
            entry->charge.bytes = total;
            job->bytes = (unsigned char *)(entry + 1);
            return 1;
        }
        meo_heap_refund(&meo_process_heap, growth);
    }
    meo_heap_refund(meo_heap, reserve);
    return 0;
}

static int meo_stream_append(void *context, const void *data, size_t size) {
    MeoStreamJob *job = (MeoStreamJob *)((char *)context - offsetof(MeoStreamJob, append));
    if (!size) return meo_io_active(&job->io);
    if (!data || size > SIZE_MAX - job->input - job->output ||
        size > INT64_MAX - job->input - job->output || job->oom) return 0;
    size_t needed = job->output + size;
    if (needed > job->capacity) {
        size_t delta = needed - job->capacity;
        size_t grow = job->capacity / 2;
        if (grow < 64) grow = 64;
        meo_lock();
        int ok = job->io.phase != MEO_IO_CANCELLED && !meo_closing;
        if (grow < delta) grow = delta;
        while (ok && !meo_io_grow_locked(&job->io, grow)) {
            if (grow == delta) { ok = 0; break; }
            grow /= 2;
            if (grow < delta) grow = delta;
        }
        meo_unlock();
        if (!ok) return 0;
        if (!meo_stream_resize(job, job->capacity + grow)) { job->oom = 1; return 0; }
        job->capacity += grow;
    } else if (!meo_io_active(&job->io)) return 0;
    memcpy(job->bytes + job->output, data, size);
    job->output = needed;
    return 1;
}

static void meo_stream_run(MeoIoOperation *op) {
    MeoStreamJob *job = (MeoStreamJob *)op;
    job->append = meo_stream_append;
    job->status = job->work(job->data, job->input, &job->append);
    meo_io_publish(op->backend, op->id, 0, 0, 0);
}
static MeoThread meo_stream_threads[MEO_STREAM_WORKERS];
static MeoIoBackend meo_stream_backend = {
    .name = "stream", .mode = MEO_IO_BLOCKING, .limit = MEO_STREAM_REQUESTS,
    .byte_limit = MEO_STREAM_BYTES, .header = sizeof(MeoStreamJob), .dispose = meo_stream_dispose,
    .pool = {.threads = meo_stream_threads, .limit = MEO_STREAM_WORKERS,
             .reserve = MEO_STREAM_RESERVE, .run = meo_stream_run}
};

static int64_t meo_stream_wait(MeoNativeBuffer *buffer, MeoStreamWork work, MeoNativeBuffer *errors, int64_t ms) {
    meo_task_prepare_wait();
    if (!buffer || buffer->length > INT64_MAX || ms < -1 || buffer == errors ||
        (errors && errors->length < 4)) return -4;
    if (!ms) return -2;
    size_t length = buffer->length;
    uint64_t deadline = ms < 0 ? UINT64_MAX : meo_deadline_after((uint64_t)ms);
    MeoIoDestination dst;
    MeoOwner weak, guard;
    if (!meo_io_capture(&dst, &weak, buffer, 0, length)) return -4;
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(&meo_stream_backend, length, NULL, &op);
    if (!op) {
        meo_release_owner();
        meo_co_checkpoint();
        if (status == MEO_IO_NOMEM) meo_out_of_memory("MEO operation allocation failed\n");
        return status == MEO_IO_BUSY ? -1 : -5;
    }
    MeoStreamJob *job = (MeoStreamJob *)op;
    job->work = work;
    job->input = length;
    memcpy(job->data, buffer->bytes, length);
    status = meo_io_run_scoped(&op, &guard, deadline, errors);
    int64_t result = status == MEO_IO_TIMEOUT ? -2 : status == MEO_IO_GONE ? -3 : -5;
    if (op) {
        job = (MeoStreamJob *)op;
        if (job->oom) meo_out_of_memory("MEO operation allocation failed\n");
        if (status == MEO_IO_COMMITTED && meo_io_resolve(&dst)) {
            result = job->status;
            if (result > 0 || (result < 0 && result >= -5)) result = -4;
            if (!result) {
                if (job->output) {
                    size_t total = length + job->output;
                    if (!meo_stream_resize(job, total))
                        meo_out_of_memory("MEO native buffer allocation failed\n");
                    memmove(job->bytes + length, job->bytes, job->output);
                    meo_native_buffer_replace(buffer, job->bytes, total);
                    job->bytes = NULL;
                }
                memcpy(buffer->bytes, job->data, length);
                result = job->output;
            }
        } else result = -3;
        meo_release_owner();
    }
    meo_release_owner();
    meo_co_checkpoint();
    return result;
}
