/* Variable-length package worker results. No managed pointers on workers. */
#ifndef VO4_STREAM_WORKERS
#define VO4_STREAM_WORKERS 3
#define VO4_STREAM_RESERVE 1
#else
#define VO4_STREAM_RESERVE 0
#endif
#ifndef VO4_STREAM_REQUESTS
#define VO4_STREAM_REQUESTS 64
#endif
#ifndef VO4_STREAM_BYTES
#define VO4_STREAM_BYTES (16 * 1024 * 1024)
#endif
#if VO4_STREAM_WORKERS < 1 || VO4_STREAM_REQUESTS < 1 || VO4_STREAM_BYTES < 1 || VO4_STREAM_BYTES > SIZE_MAX
#error Invalid stream worker limits
#endif
typedef int64_t (*VoStreamWork)(uint8_t *, int64_t, void *);
typedef struct {
    VoIoOperation io;
    VoStreamWork work;
    int (*append)(void *, const void *, size_t);
    unsigned char *bytes;
    size_t input, output, capacity;
    int64_t status;
    int oom;
    unsigned char data[];
} VoStreamJob;

static void vo_stream_dispose(VoIoOperation *op) {
    vo_heap_free(((VoStreamJob *)op)->bytes);
}

/* Grow on the worker or transfer to the receiving heap after claim.
   Reserve before realloc. On failure the original charge and pointer survive. */
static int vo_stream_resize(VoStreamJob *job, size_t size) {
    if (!job->bytes) {
        job->bytes = vo_heap_allocate(size, 0);
        return job->bytes != NULL;
    }
    if (size > SIZE_MAX - sizeof(VoCharge)) return 0;
    VoCharge *entry = (VoCharge *)job->bytes - 1;
    VoHeap *from = entry->charge.heap;
    size_t old = entry->charge.bytes, total = size + sizeof(VoCharge);
    size_t growth = total > old ? total - old : 0;
    size_t reserve = from == vo_heap ? growth : total;
    if (!vo_heap_reserve(vo_heap, VO4_ISOLATE_HEAP_BYTES, reserve)) return 0;
    if (vo_heap_reserve(&vo_process_heap, VO4_PROCESS_HEAP_BYTES, growth)) {
        if (total != old) entry = realloc(entry, total);
        if (entry) {
            if (from != vo_heap) vo_heap_refund(from, old);
            else if (old > total) vo_heap_refund(from, old - total);
            if (old > total) vo_heap_refund(&vo_process_heap, old - total);
            entry->charge.heap = vo_heap;
            entry->charge.bytes = total;
            job->bytes = (unsigned char *)(entry + 1);
            return 1;
        }
        vo_heap_refund(&vo_process_heap, growth);
    }
    vo_heap_refund(vo_heap, reserve);
    return 0;
}

static int vo_stream_append(void *context, const void *data, size_t size) {
    VoStreamJob *job = (VoStreamJob *)((char *)context - offsetof(VoStreamJob, append));
    if (!size) return vo_io_active(&job->io);
    if (!data || size > SIZE_MAX - job->input - job->output ||
        size > INT64_MAX - job->input - job->output || job->oom) return 0;
    size_t needed = job->output + size;
    if (needed > job->capacity) {
        size_t delta = needed - job->capacity;
        size_t grow = job->capacity / 2;
        if (grow < 64) grow = 64;
        vo_lock();
        int ok = job->io.phase != VO_IO_CANCELLED && !vo_closing;
        if (grow < delta) grow = delta;
        while (ok && !vo_io_grow_locked(&job->io, grow)) {
            if (grow == delta) { ok = 0; break; }
            grow /= 2;
            if (grow < delta) grow = delta;
        }
        vo_unlock();
        if (!ok) return 0;
        if (!vo_stream_resize(job, job->capacity + grow)) { job->oom = 1; return 0; }
        job->capacity += grow;
    } else if (!vo_io_active(&job->io)) return 0;
    memcpy(job->bytes + job->output, data, size);
    job->output = needed;
    return 1;
}

static void vo_stream_run(VoIoOperation *op) {
    VoStreamJob *job = (VoStreamJob *)op;
    job->append = vo_stream_append;
    job->status = job->work(job->data, job->input, &job->append);
    vo_io_publish(op->backend, op->id, 0, 0, 0);
}
static VoThread vo_stream_threads[VO4_STREAM_WORKERS];
static VoIoBackend vo_stream_backend = {
    .name = "stream", .mode = VO_IO_BLOCKING, .limit = VO4_STREAM_REQUESTS,
    .byte_limit = VO4_STREAM_BYTES, .header = sizeof(VoStreamJob), .dispose = vo_stream_dispose,
    .pool = {.threads = vo_stream_threads, .limit = VO4_STREAM_WORKERS,
             .reserve = VO4_STREAM_RESERVE, .run = vo_stream_run}
};

static int64_t vo_stream_wait(VoNativeBuffer *buffer, VoStreamWork work, VoNativeBuffer *errors, int64_t ms) {
    vo_task_prepare_wait();
    if (!buffer || buffer->length > INT64_MAX || ms < -1 || buffer == errors ||
        (errors && errors->length < 4)) return -4;
    if (!ms) return -2;
    size_t length = buffer->length;
    uint64_t deadline = ms < 0 ? UINT64_MAX : vo_deadline_after((uint64_t)ms);
    VoIoDestination dst;
    VoOwner weak, guard;
    if (!vo_io_capture(&dst, &weak, buffer, 0, length)) return -4;
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(&vo_stream_backend, length, NULL, &op);
    if (!op) {
        vo_release_owner();
        vo_co_checkpoint();
        if (status == VO_IO_NOMEM) vo_out_of_memory("VO4 operation allocation failed\n");
        return status == VO_IO_BUSY ? -1 : -5;
    }
    VoStreamJob *job = (VoStreamJob *)op;
    job->work = work;
    job->input = length;
    memcpy(job->data, buffer->bytes, length);
    status = vo_io_run_scoped(&op, &guard, deadline, errors);
    int64_t result = status == VO_IO_TIMEOUT ? -2 : status == VO_IO_GONE ? -3 : -5;
    if (op) {
        job = (VoStreamJob *)op;
        if (job->oom) vo_out_of_memory("VO4 operation allocation failed\n");
        if (status == VO_IO_COMMITTED && vo_io_resolve(&dst)) {
            result = job->status;
            if (result > 0 || (result < 0 && result >= -5)) result = -4;
            if (!result) {
                if (job->output) {
                    size_t total = length + job->output;
                    if (!vo_stream_resize(job, total))
                        vo_out_of_memory("VO4 native buffer allocation failed\n");
                    memmove(job->bytes + length, job->bytes, job->output);
                    vo_native_buffer_replace(buffer, job->bytes, total);
                    job->bytes = NULL;
                }
                memcpy(buffer->bytes, job->data, length);
                result = job->output;
            }
        } else result = -3;
        vo_release_owner();
    }
    vo_release_owner();
    vo_co_checkpoint();
    return result;
}
