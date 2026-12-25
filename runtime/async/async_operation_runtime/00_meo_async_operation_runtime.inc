#ifdef MEO_ASYNC_OPERATIONS

/* Only the owning worker touches a parked task. */
#include <string.h>
#include <limits.h>

typedef enum { MEO_IO_PENDING, MEO_IO_ARMED, MEO_IO_READY, MEO_IO_CANCELLED } MeoIoPhase;
typedef enum { MEO_IO_STALE, MEO_IO_EARLY, MEO_IO_NOTIFY, MEO_IO_DISCARDED } MeoIoNotice;
typedef enum {
    MEO_IO_ACCEPTED, MEO_IO_REJECTED, MEO_IO_BUSY, MEO_IO_STOPPED, MEO_IO_NOMEM,
    MEO_IO_INVALID, MEO_IO_CLOSED, MEO_IO_WAIT, MEO_IO_COMMITTED, MEO_IO_FAILED,
    MEO_IO_GONE, MEO_IO_TIMEOUT
} MeoIoResult;

#ifndef MEO_IO_REQUESTS
#define MEO_IO_REQUESTS 1024
#endif
#ifndef MEO_IO_BYTES
#define MEO_IO_BYTES (64 * 1024 * 1024)
#endif
#ifndef MEO_IO_RELIEF_MS
#define MEO_IO_RELIEF_MS 50
#endif
#if MEO_IO_RELIEF_MS < 0
#error Invalid blocking pool relief delay
#endif
#ifndef MEO_IO_WORKERS
#define MEO_IO_WORKERS 8
#endif
#if MEO_IO_REQUESTS < 1 || MEO_IO_REQUESTS > SIZE_MAX || MEO_IO_BYTES < 1 || MEO_IO_BYTES > SIZE_MAX || MEO_IO_WORKERS < 1 || MEO_IO_WORKERS > UINT_MAX
#error Invalid asynchronous operation limits
#endif

/* Leave a quarter for peers. Round the share down without overflowing,
   but keep a one-unit process budget usable. */
#define MEO_IO_DEFAULT_SHARE(n) ((n) == 1 ? 1 : (n) - (n) / 4 - ((n) % 4 != 0))
#ifndef MEO_IO_ISOLATE_REQUESTS
#define MEO_IO_ISOLATE_REQUESTS MEO_IO_DEFAULT_SHARE(MEO_IO_REQUESTS)
#endif
#ifndef MEO_IO_ISOLATE_BYTES
#define MEO_IO_ISOLATE_BYTES MEO_IO_DEFAULT_SHARE(MEO_IO_BYTES)
#endif
#if MEO_IO_ISOLATE_REQUESTS < 1 || MEO_IO_ISOLATE_REQUESTS > MEO_IO_REQUESTS || MEO_IO_ISOLATE_BYTES < 1 || MEO_IO_ISOLATE_BYTES > MEO_IO_BYTES
#error Invalid per-isolate asynchronous limits
#endif

/* Only native counters survive isolate shutdown. The last refund owns
   disposal after detach, even for late foreign callback acknowledgements. */
typedef struct MeoIoBudget {
    size_t slots, bytes;
    int detached;
} MeoIoBudget;

static void meo_io_detach_budget_locked(MeoIsolate *owner) {
    MeoIoBudget *b = owner->io_budget;
    owner->io_budget = NULL;
    if (!b) return;
    b->detached = 1;
    if (!b->slots && !b->bytes) meo_heap_free(b);
}

/* Process-wide reservations include admissions in progress and revoked
   work until disposal. No waiting for quota while holding another slot. */
static size_t meo_io_requests, meo_io_buffer_bytes;
static int meo_io_reserve_locked(MeoIoBudget *b, size_t slots, size_t bytes) {
    if (slots > MEO_IO_REQUESTS - meo_io_requests || bytes > MEO_IO_BYTES - meo_io_buffer_bytes)
        return 0;
    if (b) {
        if (slots > MEO_IO_ISOLATE_REQUESTS - b->slots || bytes > MEO_IO_ISOLATE_BYTES - b->bytes) return 0;
        b->slots += slots;
        b->bytes += bytes;
    }
    meo_io_requests += slots;
    meo_io_buffer_bytes += bytes;
    return 1;
}

static void meo_io_refund_locked(MeoIoBudget *b, size_t slots, size_t bytes) {
    if (b) {
        if (slots > b->slots || bytes > b->bytes) abort();
        b->slots -= slots;
        b->bytes -= bytes;
        if (b->detached && !b->slots && !b->bytes) meo_heap_free(b);
    }
    if (slots > meo_io_requests || bytes > meo_io_buffer_bytes) abort();
    meo_io_requests -= slots;
    meo_io_buffer_bytes -= bytes;
}

typedef struct MeoIoOperation MeoIoOperation;

/* Native-only retirement record. Workers never follow a managed owner.
   The scheduler lock serializes admission, detach and final completion. */
typedef struct MeoIoLifetime {
    struct MeoIoLifetime *next;
    MeoIsolate *owner;
    size_t pending;
    void *retired;
    void (*release)(void *);
    int64_t (*release_status)(void *);
} MeoIoLifetime;

/* Private adapters live through scheduler shutdown. Backends get a
   by-value ticket, never a task, owner, registry node or stack pointer. */
typedef struct MeoIoBackend MeoIoBackend;
typedef struct {
    uint64_t id;
    unsigned char *data;
    size_t capacity, input_size;
} MeoIoRequest;

typedef struct {
    MeoThread *threads;
    unsigned limit, started, running, busy;
    unsigned reserve; /* Last slot is for a stalled queue only. */
    uint64_t relief_at;
    MeoIoOperation *head, *tail;
    void (*run)(MeoIoOperation *);
} MeoIoPool;

typedef enum { MEO_IO_READINESS, MEO_IO_COMPLETION, MEO_IO_BLOCKING } MeoIoMode;

struct MeoIoBackend {
    MeoIoMode mode;
    size_t limit;
    void *context;
    int (*submit)(void *, MeoIoRequest);
    int (*work)(void *, MeoIoRequest, size_t *);
    void (*cancel)(void *, uint64_t);
    void (*stop)(void *);
    void (*drain)(void *);
    MeoIoPool pool;
    /* Built-in policies are immutable after installation. A custom record
       embeds the common header and owns its result through disposal. */
    const char *name;
    size_t header, byte_limit;
    void (*dispose)(MeoIoOperation *);
    int local_ack, prepaid, await_disarm;
    /* Registry fields protected by the scheduler lock. */
    MeoIoBackend *next;
    size_t pending, bytes;
    uint64_t number;
};

typedef struct {
    MeoIoLifetime *life;
    void *handle;
} MeoIoLease;

struct MeoIoOperation {
    MeoIoBudget *budget;
    MeoIoLease *leases;
    size_t lease_count;
    MeoIoBackend *backend;
    MeoIoOperation *queued_next;
    /* Only the first job of an isolate carries the FIFO and rotation links. */
    MeoIoOperation *queue_tail, *next_owner;
    MeoIsolate *owner;
    MeoIoLifetime *lifetime;
    struct MeoIoOperation *next;
    uint64_t id, started_ms;
    MeoIoPhase phase;
    MeoIsolate *notify;
    size_t capacity, transferred, input_size, charged;
    MeoIoResult result;
    unsigned long native_code;
};

static MeoIoBackend meo_io_native = {.name = "native", .mode = MEO_IO_COMPLETION, .limit = MEO_IO_REQUESTS};
static MeoIoBackend *meo_io_backends;

static int meo_io_registered_locked(MeoIoBackend *backend) {
    for (MeoIoBackend *b = meo_io_backends; b; b = b->next)
        if (b == backend) return 1;
    return 0;
}

/* Install static providers before scheduling, or under the pool lock. */
static void meo_io_install(MeoIoBackend *backend) {
    if (meo_io_registered_locked(backend) || !backend->limit || backend->pending || backend->bytes)
        abort();
    backend->next = meo_io_backends;
    meo_io_backends = backend;
}
static MeoHeap meo_io_heap;
static MeoIoOperation *meo_io_pending;
static uint64_t meo_io_last_id, meo_io_last_backend;
static int meo_io_drained, meo_io_monitor_required;
static MeoIoBackend *meo_io_active_backend;
static size_t meo_io_provider;
static const char *meo_io_shutdown_stage;
static uint64_t meo_io_stage_start;
#ifdef MEO_SHUTDOWN_TRACE
static size_t meo_io_cancel_count, meo_io_dispose_count;
#endif
static void meo_io_progress(MeoIoBackend *backend, const char *stage, size_t provider) {
    meo_lock();
    meo_io_active_backend = backend;
    meo_io_shutdown_stage = stage;
    meo_io_provider = provider;
    meo_io_stage_start = meo_millis();
#ifdef MEO_SHUTDOWN_TRACE
    size_t cancelled = meo_io_cancel_count, disposed = meo_io_dispose_count;
    size_t pending = meo_io_requests, bytes = meo_io_buffer_bytes;
    uint64_t stamp = meo_io_stage_start;
#endif
    meo_unlock();
#ifdef MEO_SHUTDOWN_TRACE
    fprintf(stderr, "MEO %llu ms %s provider #%zu cancelled %zu disposed %zu requests %zu bytes %zu\n",
            (unsigned long long)stamp, stage, provider, cancelled, disposed, pending, bytes);
    fflush(stderr);
#endif
}
static MeoWorker *meo_choose_worker_locked(void);

/* Snapshot under the lock. Never print while holding it or retain a record
   across unlock. Keep the diagnostic bounded even under memory pressure. */
static void meo_io_report_locked(void) {
    struct { uint64_t id, backend, age; const char *kind, *state; } rows[8];
    size_t count = 0, total = 0;
    uint64_t now = meo_millis();
    for (MeoIoOperation *op = meo_io_pending; op; op = op->next) {
        ++total;
        if (count == sizeof(rows) / sizeof(rows[0])) continue;
        MeoIoBackend *b = op->backend;
        rows[count].id = op->id;
        rows[count].backend = b->number;
        rows[count].kind = b->name ? b->name :
                           b->mode == MEO_IO_BLOCKING ? "blocking" :
                           b->mode == MEO_IO_READINESS ? "readiness" : "completion";
        rows[count].age = now - op->started_ms;
        rows[count].state = op->phase == MEO_IO_READY ? "awaiting delivery" :
                            op->phase == MEO_IO_CANCELLED ? "awaiting acknowledgement" : "outstanding";
        ++count;
    }
    const char *stage = meo_io_shutdown_stage;
    size_t provider = meo_io_provider;
    uint64_t elapsed = now - meo_io_stage_start;
    MeoIoBackend *active = meo_io_active_backend;
    size_t bytes = active ? active->bytes : 0, pending = active ? active->pending : 0;
    uint64_t number = active ? active->number : 0;
    if (stage) {
        meo_unlock();
        fprintf(stderr, "MEO shutdown %s backend #%llu provider #%zu age %llu ms pending %zu bytes %zu\n",
                stage, (unsigned long long)number, provider, (unsigned long long)elapsed, pending, bytes);
        meo_lock();
    }
    if (!total) return;
    meo_unlock();
    fprintf(stderr, "MEO outstanding asynchronous operations: %zu\n", total);
    for (size_t i = 0; i < count; ++i)
        fprintf(stderr, "MEO %s backend #%llu operation #%llu age %llu ms: %s\n",
                rows[i].kind, (unsigned long long)rows[i].backend, (unsigned long long)rows[i].id,
                (unsigned long long)rows[i].age, rows[i].state);
    meo_lock();
}

static int meo_io_resource_busy(MeoNativeResource *resource) {
    meo_lock();
    int busy = resource->lifetime && resource->lifetime->pending;
    meo_unlock();
    return busy;
}

/* Worker admission rotates nonempty isolate FIFOs under the scheduler
   lock. All jobs already hold their normal request and byte reservations. */
static void meo_io_append_owner_locked(MeoIoPool *pool, MeoIoOperation *first) {
    if (pool->tail) pool->tail->next_owner = first;
    else pool->head = first;
    pool->tail = first;
}

static void meo_io_arm_relief_locked(MeoIoPool *pool) {
    if (MEO_IO_RELIEF_MS && pool->reserve && pool->busy == pool->limit - 1 &&
        pool->started == pool->busy && pool->started < MEO_IO_WORKERS && !meo_closing) {
        pool->relief_at = meo_deadline_after(MEO_IO_RELIEF_MS);
    }
}

static void meo_io_enqueue_locked(MeoIoPool *pool, MeoIoOperation *op) {
    if (!pool->head) meo_io_arm_relief_locked(pool);
    MeoIoOperation *first = pool->head;
    while (first && first->owner != op->owner) first = first->next_owner;
    if (first) {
        first->queue_tail->queued_next = op;
        first->queue_tail = op;
    } else {
        op->queue_tail = op;
        meo_io_append_owner_locked(pool, op);
    }
    meo_signal();
}

/* Cancellation preserves the owner's place. Only a dispatch spends a turn. */
static int meo_io_remove_locked(MeoIoPool *pool, MeoIoOperation *op, int dispatch) {
    MeoIoOperation **link = &pool->head, *prev = NULL;
    while (*link && (*link)->owner != op->owner) {
        prev = *link;
        link = &prev->next_owner;
    }
    MeoIoOperation *first = *link;
    if (!first) return 0;
    if (first != op) {
        MeoIoOperation *before = first;
        while (before && before->queued_next != op) before = before->queued_next;
        if (!before) return 0; /* already running */
        before->queued_next = op->queued_next;
        if (first->queue_tail == op) first->queue_tail = before;
    } else {
        MeoIoOperation *next = op->queued_next;
        if (next) next->queue_tail = op->queue_tail;
        if (next && !dispatch) {
            next->next_owner = op->next_owner;
            *link = next;
            if (pool->tail == op) pool->tail = next;
        } else {
            *link = op->next_owner;
            if (pool->tail == op) pool->tail = prev;
            if (next) meo_io_append_owner_locked(pool, next);
        }
    }
    if (!pool->head) pool->relief_at = 0;
    op->queued_next = op->queue_tail = op->next_owner = NULL;
    return 1;
}

static void meo_io_free(void *record);

/* Only the party unlinking a record can dispose of it. Otherwise the
   final backend notification inherits that responsibility. */
static int meo_io_revoke_locked(MeoIoOperation **link, int quiescent) {
    MeoIoOperation *op = *link;
    int queued = op->backend->mode == MEO_IO_BLOCKING &&
                 meo_io_remove_locked(&op->backend->pool, op, 0);
    op->notify = op->owner = NULL;
    if (quiescent || op->phase == MEO_IO_READY || queued) {
        *link = op->next;
        return 1;
    }
    op->phase = MEO_IO_CANCELLED;
    return 0;
}

/* Logical close has already invalidated the slot and its views. */
static int meo_io_uses(const MeoIoOperation *op, const MeoIoLifetime *life) {
    if (op->lifetime == life) return 1;
    for (size_t i = 0; i < op->lease_count; ++i)
        if (op->leases[i].life == life) return 1;
    return 0;
}

static int meo_io_defer_release(MeoNativeResource *resource, void *handle) {
    meo_lock();
    MeoIoLifetime *life = resource->lifetime;
    resource->lifetime = NULL;
    if (life->owner != meo_isolate || life->retired) abort();
    if (!life->pending) {
        meo_unlock();
        meo_heap_free(life);
        return 0;
    }
    life->retired = handle;
    life->release = resource->release;
    life->release_status = resource->release_status;
    ++life->owner->retiring;
    /* Revoke delivery even if the caller has not yet installed a wait.
       Completed buffers can go now. A backend still writing keeps its
       buffer until the first terminal notice, including after cancellation. */
    MeoIoOperation *ready = NULL;
    MeoIoOperation **link = &meo_io_pending;
    while (*link) {
        MeoIoOperation *op = *link;
        if (!meo_io_uses(op, life)) { link = &op->next; continue; }
        if (meo_io_revoke_locked(link, 0)) {
            op->next = ready;
            ready = op;
        } else {
            link = &op->next;
        }
    }
    meo_notify_locked(life->owner);
    meo_unlock();
    while (ready) {
        MeoIoOperation *op = ready;
        ready = ready->next;
        meo_io_free(op);
    }
    return 1;
}

/* Last completion only queues work. Release callbacks run outside the lock
   on the original isolate after both delivery and backend access end. */
static void meo_io_retire(MeoIoLifetime *life) {
    if (!life) return;
    meo_lock();
    if (!life->pending) abort();
    if (!--life->pending && life->retired) {
        life->next = life->owner->releases;
        life->owner->releases = life;
        meo_notify_locked(life->owner);
    }
    meo_unlock();
}

static void meo_io_drain_releases(void) {
    meo_lock();
    MeoIoLifetime *list = meo_isolate->releases;
    meo_isolate->releases = NULL;
    meo_unlock();
    while (list) {
        MeoIoLifetime *life = list;
        list = life->next;
        MeoNativeResource retired = {.handle = life->retired, .release = life->release,
                                     .release_status = life->release_status};
        meo_native_resource_release((MeoObject *)&retired);
        meo_heap_free(life);
        --meo_isolate->retiring;
    }
}

static int meo_io_charge_locked(MeoIoBudget *budget, MeoIoBackend *backend, size_t slots, size_t bytes) {
    if ((backend->byte_limit && bytes > backend->byte_limit - backend->bytes) ||
        !meo_io_reserve_locked(budget, slots, bytes)) return 0;
    backend->bytes += bytes;
    return 1;
}

/* Dynamic result storage shares the original request and its refund. */
static int meo_io_grow_locked(MeoIoOperation *op, size_t bytes) {
    if (!meo_io_charge_locked(op->budget, op->backend, 0, bytes)) return 0;
    op->charged += bytes;
    return 1;
}

static void meo_io_refund_operation_locked(MeoIoBudget *budget, MeoIoBackend *backend, size_t bytes) {
    if (!backend->pending || bytes > backend->bytes) abort();
    meo_io_refund_locked(budget, !backend->prepaid, bytes);
    backend->bytes -= bytes;
    if (!--backend->pending && meo_closing) meo_signal();
}

static void meo_io_free(void *record) {
    MeoReleaseErrors saved = meo_release_save();
    MeoIoOperation *op = record;
    MeoIoLifetime *life = op->lifetime;
    MeoIoBackend *backend = op->backend;
    size_t charged = op->charged;
    MeoIoBudget *budget = op->budget;
    if (backend->dispose) backend->dispose(op);
    for (size_t i = 0; i < op->lease_count; ++i)
        meo_io_retire(op->leases[i].life);
    meo_heap_free(op);
    meo_io_retire(life);
    meo_lock();
    meo_io_refund_operation_locked(budget, backend, charged);
#ifdef MEO_SHUTDOWN_TRACE
    ++meo_io_dispose_count;
#endif
    meo_unlock();
    meo_release_restore(saved);
}

static MeoIoOperation **meo_io_find_locked(uint64_t id) {
    MeoIoOperation **link = &meo_io_pending;
    while (*link && (*link)->id != id)
        link = &(*link)->next;
    return link;
}

/* Backend-visible bytes belong to the operation heap. Owner-only staging
   stays charged to its isolate. Neither stores managed data. */
static void *meo_io_allocate(MeoHeap *heap, size_t header, size_t capacity) {
    if (capacity > SIZE_MAX - header) return NULL;
    MeoHeap *saved = meo_heap;
    meo_heap = heap;
    void *storage = meo_heap_allocate(header + capacity, header != 0);
    meo_heap = saved;
    return storage;
}

/* Only the admitting isolate creates its counter. Equal limits need none. */
static int meo_io_prepare_budget(void) {
#if MEO_IO_ISOLATE_REQUESTS < MEO_IO_REQUESTS || MEO_IO_ISOLATE_BYTES < MEO_IO_BYTES
    if (!meo_isolate->io_budget) {
        meo_isolate->io_budget = meo_io_allocate(&meo_io_heap, sizeof(MeoIoBudget), 0);
        if (!meo_isolate->io_budget) return 0;
    }
#endif
    return 1;
}

/* Standalone staging and retained queues use the same reservation path
   as records. Register the cleanup guard before any fallible follow-up. */
static void meo_io_refund(size_t slots, size_t bytes) {
    meo_lock();
    meo_io_refund_locked(meo_isolate->io_budget, slots, bytes);
    meo_unlock();
}

static void *meo_io_stage(MeoHeap *heap, unsigned slots, size_t header, size_t capacity,
                         const char *failure) {
    if (!meo_io_prepare_budget()) meo_out_of_memory(failure);
    meo_lock();
    int reserved = !meo_closing && !meo_isolate_stopping() && meo_io_reserve_locked(meo_isolate->io_budget, slots, capacity);
    meo_unlock();
    if (!reserved) { meo_co_checkpoint(); return NULL; }
    void *data = meo_io_allocate(heap, header, capacity);
    if (!data) {
        meo_io_refund(slots, capacity);
        meo_out_of_memory(failure);
    }
    return data;
}

static unsigned char *meo_io_bytes(MeoIoOperation *op) {
    return op && op->capacity ? (unsigned char *)(op + 1) : NULL;
}

/* Validate the entire copy before modifying any byte. */
static int meo_io_copy(void *dst, size_t capacity, const void *src, size_t bytes) {
    if (bytes > capacity || (bytes && (!src || !dst))) return 0;
    if (bytes) memcpy(dst, src, bytes);
    return 1;
}

static int meo_io_range(const MeoNativeBuffer *buffer, size_t offset, size_t length) {
    return buffer && buffer->bytes && buffer->view_epoch != UINT64_MAX &&
           offset <= buffer->length && length <= buffer->length - offset;
}

/* Only the suspended owner keeps this weak identity. Never give it to a
   provider or cache a pointer into a mutable buffer across a stack switch. */
typedef struct {
    MeoWeakControl *volatile identity;
    MeoIsolate *owner;
    uint64_t epoch;
    size_t offset, length;
} MeoIoDestination;

static int meo_io_capture(MeoIoDestination *dst, MeoOwner *guard, MeoNativeBuffer *buffer,
                         size_t offset, size_t length) {
    if (!meo_isolate || !meo_io_range(buffer, offset, length)) return 0;
    *dst = (MeoIoDestination){NULL, meo_isolate, buffer->view_epoch, offset, length};
    meo_track_weak(guard, &dst->identity);
    dst->identity = meo_weak_from_owner(&buffer->header);
    return 1;
}

static unsigned char *meo_io_resolve(const MeoIoDestination *dst) {
    if (dst->owner != meo_isolate) return NULL;
    MeoNativeBuffer *buffer = (MeoNativeBuffer *)meo_weak_target(dst->identity);
    if (!meo_io_range(buffer, dst->offset, dst->length) || buffer->view_epoch != dst->epoch)
        return NULL;
    return buffer->bytes + dst->offset;
}

/* The backend may use the buffer until its first terminal notification.
   Only the non-reused ID may appear in subsequent notifications. */
/* All operation types reserve capacity before allocation and publish an
   ID only after validating shutdown a second time. */
static MeoIoResult meo_io_admit(MeoIoBackend *backend, size_t bytes, MeoIoLifetime *life,
                              MeoIoOperation **out) {
    *out = NULL;
    if (!meo_isolate || !backend) return MEO_IO_INVALID;
    size_t header = backend->header ? backend->header : sizeof(MeoIoOperation);
    if (header < sizeof(MeoIoOperation) || bytes > SIZE_MAX - header ||
        (backend->mode == MEO_IO_READINESS && bytes)) return MEO_IO_INVALID;
    if (!meo_io_prepare_budget()) return MEO_IO_NOMEM;
    MeoIoBudget *budget = backend->prepaid && !bytes ? NULL : meo_isolate->io_budget;
    meo_lock();
    MeoIoResult status = MEO_IO_ACCEPTED;
    if (meo_closing || meo_isolate_stopping() || meo_io_last_id == UINT64_MAX) status = MEO_IO_STOPPED;
    else if (!meo_io_registered_locked(backend)) status = MEO_IO_INVALID;
    else if (backend->pending >= backend->limit ||
             !meo_io_charge_locked(budget, backend, !backend->prepaid, bytes)) status = MEO_IO_BUSY;
    else ++backend->pending;
    meo_unlock();
    if (status != MEO_IO_ACCEPTED) return status;

    MeoIoOperation *op = meo_io_allocate(&meo_io_heap, header, bytes);
    meo_lock();
    if (meo_closing || meo_isolate_stopping() || meo_io_last_id == UINT64_MAX) status = MEO_IO_STOPPED;
    else if (!op) status = MEO_IO_NOMEM;
    if (status != MEO_IO_ACCEPTED) {
        meo_heap_free(op);
        meo_io_refund_operation_locked(budget, backend, bytes);
        meo_unlock();
        return status;
    }
    op->backend = backend;
    op->charged = bytes;
    op->budget = budget;
    op->owner = meo_isolate;
    op->id = ++meo_io_last_id;
    op->started_ms = meo_millis();
    op->capacity = backend->header ? 0 : bytes;
    op->lifetime = life;
    if (life) ++life->pending;
    op->next = meo_io_pending;
    meo_io_pending = op;
    meo_unlock();
    *out = op;
    return MEO_IO_ACCEPTED;
}

static uint64_t meo_io_begin(size_t capacity, unsigned char **buffer) {
    MeoIoOperation *op;
    meo_io_admit(&meo_io_native, capacity, NULL, &op);
    *buffer = meo_io_bytes(op);
    return op ? op->id : 0;
}

static uint64_t meo_io_start(MeoIoBackend *backend, size_t capacity, unsigned char **buffer) {
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(backend, capacity, NULL, &op);
    if (!op) {
        meo_co_checkpoint();
        if (status == MEO_IO_NOMEM) meo_out_of_memory("MEO operation allocation failed\n");
        return 0;
    }
    if (buffer) *buffer = meo_io_bytes(op);
    return op->id;
}

/* Private backend admission. No user pointer crosses the asynchronous
   boundary. Only the native token and operation storage leave the owner. */
static MeoIoResult meo_io_prepare_resource(MeoNativeResource *resource, MeoIoLifetime **out) {
    if (!meo_isolate || !resource || resource->runtime != meo_active_runtime ||
        resource->provider || resource->dependents) return MEO_IO_INVALID;
    if (!resource->handle) return MEO_IO_CLOSED;
    if (meo_isolate_stopping() || !meo_current || meo_current->co.cancel_requested) return MEO_IO_STOPPED;
    MeoIoLifetime *life = resource->lifetime;
    if (life && life->owner != meo_isolate) return MEO_IO_INVALID;
    if (!life) {
        life = meo_heap_allocate(sizeof(*life), 1);
        if (!life) return MEO_IO_NOMEM;
        life->owner = meo_isolate;
    }
    *out = life;
    return MEO_IO_ACCEPTED;
}

static MeoIoResult meo_io_bind_resource(MeoIoBackend *backend, MeoNativeResource *resource,
                                      size_t capacity, MeoIoOperation **out, void **handle) {
    *out = NULL;
    *handle = NULL;
    MeoIoLifetime *life;
    MeoIoResult check = meo_io_prepare_resource(resource, &life);
    if (check != MEO_IO_ACCEPTED) return check;
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(backend, capacity, life, &op);
    if (!op) {
        if (!resource->lifetime) meo_heap_free(life);
        return status;
    }
    resource->lifetime = life;
    *out = op;
    *handle = resource->handle;
    return MEO_IO_ACCEPTED;
}

static MeoIoResult meo_native_resource_admit(MeoNativeResource *resource, size_t capacity,
                                            unsigned char **buffer, void **handle, uint64_t *id) {
    MeoIoOperation *op;
    MeoIoResult status = meo_io_bind_resource(&meo_io_native, resource, capacity, &op, handle);
    *buffer = op ? meo_io_bytes(op) : NULL;
    *id = op ? op->id : 0;
    return status;
}

static uint64_t meo_native_resource_begin_io(MeoNativeResource *resource, size_t capacity,
                                             unsigned char **buffer, void **handle) {
    uint64_t id;
    meo_native_resource_admit(resource, capacity, buffer, handle, &id);
    return id;
}

static MeoIoNotice meo_io_publish(MeoIoBackend *backend, uint64_t id, size_t transferred,
                                 int failed, unsigned long native_code) {
    meo_lock();
    MeoIoOperation **link = meo_io_find_locked(id);
    MeoIoOperation *op = *link;
    if (!op || op->backend != backend || op->phase == MEO_IO_READY) {
        meo_unlock();
        return MEO_IO_STALE;
    }
    if (op->phase == MEO_IO_CANCELLED) {
        /* A notice cannot acknowledge synchronous withdrawal of a live watch. */
        if (backend->await_disarm && op->owner) {
            meo_unlock();
            return MEO_IO_DISCARDED;
        }
        *link = op->next;
        meo_unlock();
        meo_io_free(op);
        return MEO_IO_DISCARDED;
    }
    MeoIoNotice notice = op->phase == MEO_IO_ARMED ? MEO_IO_NOTIFY : MEO_IO_EARLY;
    op->result = failed ? MEO_IO_FAILED : transferred > op->capacity ? MEO_IO_INVALID : MEO_IO_COMMITTED;
    op->native_code = failed ? native_code : 0;
    op->transferred = transferred;
    op->phase = MEO_IO_READY;
    if (op->notify)
        meo_notify_locked(op->notify);
    meo_unlock();
    return notice;
}

static MeoIoNotice meo_io_complete(MeoIoBackend *backend, uint64_t id, size_t transferred, int failed) {
    return meo_io_publish(backend, id, transferred, failed, 0);
}

static MeoIoNotice meo_io_finish(uint64_t id, size_t transferred, int failed) {
    return meo_io_complete(&meo_io_native, id, transferred, failed);
}

/* Once unlinked, only the disposer may dereference the record. A racing
   terminal publication can free a revoked record before the hook runs. */
static void meo_io_withdraw_locked(MeoIoOperation **link, int quiescent) {
    MeoIoOperation *op = *link;
    if (!op || !op->owner || op->owner != meo_isolate) return;
    if (op->notify) meo_notify_locked(op->notify);
    MeoIoBackend *backend = op->backend;
    uint64_t id = op->id;
    int reclaim = meo_io_revoke_locked(link, quiescent);
    if (!reclaim && !backend->cancel) return;
    meo_unlock();
    if (reclaim) meo_io_free(op);
    else {
        MeoReleaseErrors saved = meo_release_save();
        backend->cancel(backend->context, id);
        meo_release_restore(saved);
    }
    meo_lock();
}

static void meo_io_withdraw(uint64_t id, int quiescent) {
    meo_lock();
    meo_io_withdraw_locked(meo_io_find_locked(id), quiescent);
    meo_unlock();
}

/* A cancelled task relinquishes delivery, never the backend's buffer. */
static void meo_io_cancel(void *slot) {
    meo_io_withdraw(*(uint64_t *)slot, 0);
}

/* Only after rejected submission or synchronous unregistration. Any
   later notification must carry the ID alone. */
static void meo_io_abandon(uint64_t id) {
    if (id) meo_io_withdraw(id, 1);
}

static int meo_io_deliverable_locked(const MeoIoOperation *op) {
    return op && op->owner == meo_isolate && op->phase != MEO_IO_CANCELLED &&
           !(op->lifetime && op->lifetime->retired);
}

/* Claim once under the stop lock. A successful claimant owns the record
   through the non-suspending copy, even if result construction fails. */
static MeoIoResult meo_io_claim(uint64_t id, const MeoIoBackend *custom, MeoIoOperation **out) {
    *out = NULL;
    meo_lock();
    MeoIoOperation **link = meo_io_find_locked(id);
    MeoIoOperation *op = *link;
    if (!meo_io_deliverable_locked(op) || (op->backend->header ? op->backend : NULL) != custom ||
        meo_isolate_stopping() || meo_current->co.cancel_requested) {
        meo_unlock();
        return MEO_IO_GONE;
    }
    if (op->phase != MEO_IO_READY) {
        op->phase = MEO_IO_ARMED;
        meo_unlock();
        return MEO_IO_WAIT;
    }
    *link = op->next;
    *out = op;
    meo_unlock();
    return op->result;
}

static MeoIoResult meo_io_receive_code(uint64_t id, void *destination, size_t capacity,
                                     size_t *written, unsigned long *native_code) {
    if (native_code) *native_code = 0;
    MeoIoOperation *op;
    MeoIoResult result = meo_io_claim(id, NULL, &op);
    if (!op) return result;
    if (native_code) *native_code = op->native_code;
    if (result == MEO_IO_COMMITTED) {
        if (!written || !meo_io_copy(destination, capacity, meo_io_bytes(op), op->transferred))
            result = MEO_IO_INVALID;
        else
            *written = op->transferred;
    }
    meo_io_free(op);
    return result;
}

static MeoIoResult meo_io_receive(uint64_t id, void *destination, size_t capacity, size_t *written) {
    return meo_io_receive_code(id, destination, capacity, written, NULL);
}

typedef struct MeoIoWait {
    struct MeoIoWait *next, **previous;
    MeoTask *task;
    MeoIsolate *job;
    uint64_t id, deadline;
    int expired;
} MeoIoWait;

/* One sorted list per pinned scheduler thread, including the entry thread.
   UINT64_MAX means completion only; ID zero means deadline only. */
static MEO_RUNTIME_THREAD_LOCAL MeoIoWait *meo_io_waits;

#ifdef ASYNC_OPERATION_PROBE
static MEO_RUNTIME_THREAD_LOCAL unsigned meo_io_timed_sleeps;
#endif

static unsigned long meo_io_start_worker_locked(MeoIoPool *pool);

/* Reuse scheduler sleeps. One attempt per stall, even if thread creation
   fails. Existing workers retain the queue and all accepted reservations. */
static uint64_t meo_io_deadline_locked(void) {
    uint64_t next = meo_io_waits ? meo_io_waits->deadline : UINT64_MAX;
    if (!meo_io_pending && next == UINT64_MAX) return next;
    uint64_t now = meo_millis();
    if (MEO_IO_RELIEF_MS && !meo_closing && meo_io_pending) {
        for (MeoIoBackend *b = meo_io_backends; b; b = b->next) {
            MeoIoPool *pool = &b->pool;
            if (b->mode != MEO_IO_BLOCKING || !pool->relief_at) continue;
            if (pool->relief_at <= now) {
                pool->relief_at = 0;
                if (pool->head) (void)meo_io_start_worker_locked(pool);
            } else if (pool->relief_at < next) next = pool->relief_at;
        }
    }
    /* Queue the entire due prefix in deadline order, once per isolate. */
    for (MeoIoWait *w = meo_io_waits; w && w->deadline <= now; w = w->next)
        meo_notify_locked(w->job);
    return next;
}

static void meo_io_sleep_locked(uint64_t deadline) {
    if (deadline == UINT64_MAX) {
        meo_wait();
        return;
    }
    uint64_t now = meo_millis();
    if (deadline > now) {
#ifdef ASYNC_OPERATION_PROBE
        ++meo_io_timed_sleeps;
#endif
        meo_wait_ms(deadline - now);
    }
}

static int meo_io_register_locked(MeoIoWait *wait) {
    if (wait->id) {
        MeoIoOperation *op = *meo_io_find_locked(wait->id);
        if (!meo_io_deliverable_locked(op) || op->phase == MEO_IO_READY)
            return 0;
        if (op->notify) abort();
        op->phase = MEO_IO_ARMED;
        op->notify = wait->job;
    }
    MeoIoWait **link = &meo_io_waits;
    while (*link && (*link)->deadline <= wait->deadline)
        link = &(*link)->next;
    wait->previous = link;
    wait->next = *link;
    if (wait->next) wait->next->previous = &wait->next;
    *link = wait;
    wait->task->io_wait = wait;
    return 1;
}

static void meo_io_detach_locked(MeoIoWait *wait, MeoIoOperation *op) {
    if (wait->job != meo_isolate || wait->task->io_wait != wait) abort();
    *wait->previous = wait->next;
    if (wait->next) wait->next->previous = wait->previous;
    wait->task->io_wait = NULL;
    if (op) op->notify = NULL;
}

/* Registered and queued work can be withdrawn now. Local watches still
   need their guard to unregister before acknowledging final access. */
static void meo_io_cancel_wait_locked(MeoIoWait *wait, MeoIoOperation **link) {
    MeoIoOperation *op = link ? *link : NULL;
    meo_io_detach_locked(wait, op);
    if (!op || op->owner != meo_isolate) return;
#ifdef MEO_SHUTDOWN_TRACE
    ++meo_io_cancel_count;
#endif
    if (!op->backend->local_ack || (op->phase == MEO_IO_READY && !op->backend->await_disarm))
        meo_io_withdraw_locked(link, 0);
    else
        op->phase = MEO_IO_CANCELLED;
}

static void meo_io_unwait(MeoTask *task) {
    meo_lock();
    MeoIoWait *wait = task->io_wait;
    meo_io_cancel_wait_locked(wait, wait->id ? meo_io_find_locked(wait->id) : NULL);
    meo_unlock();
}

static void meo_io_collect(void) {
    meo_io_drain_releases();
    if (!meo_io_waits) return;
    meo_lock();
    uint64_t now = meo_millis();
    for (MeoIoWait *wait = meo_io_waits, *next; wait; wait = next) {
        next = wait->next;
        if (wait->job != meo_isolate) continue;
        MeoIoOperation **link = wait->id ? meo_io_find_locked(wait->id) : NULL;
        MeoIoOperation *op = link ? *link : NULL;
        /* Publication wins over expiry. Only pending work can time out. */
        if (!wait->id || (meo_io_deliverable_locked(op) && op->phase == MEO_IO_ARMED)) {
            if (wait->deadline > now) continue;
            wait->expired = 1;
            meo_io_cancel_wait_locked(wait, link);
        } else {
            meo_io_detach_locked(wait, op);
        }
        meo_task_queue(wait->task, 0);
    }
    meo_unlock();
}

#ifdef ASYNC_OPERATION_PROBE
static void meo_probe_before_park(uint64_t id);
#endif

/* The caller guards the ID through cancellation and final receive. Register
   under the publication lock so even a notification before park is retained. */
static int meo_io_wait_ready(uint64_t id, uint64_t deadline) {
    meo_task_prepare_wait();
    if (!id && deadline == UINT64_MAX) {
        fputs("MEO invalid asynchronous wait\n", stderr);
        meo_cleanup_and_exit();
    }
    MeoIoWait wait = {.task = meo_current, .job = meo_isolate, .id = id, .deadline = deadline};
    meo_lock();
    int registered = meo_io_register_locked(&wait);
    meo_unlock();
    if (!registered) return 1;
#ifdef ASYNC_OPERATION_PROBE
    meo_probe_before_park(id);
#endif
    meo_task_park();
    return !wait.expired;
}

static MeoIoResult meo_io_await(uint64_t id, uint64_t deadline, void *out, size_t capacity, size_t *written) {
    return meo_io_wait_ready(id, deadline) ? meo_io_receive(id, out, capacity, written) : MEO_IO_TIMEOUT;
}

/* The ID guard still owns an unread result if the destination expired. */
static MeoIoResult meo_io_await_buffer(uint64_t id, uint64_t deadline,
                                     const MeoIoDestination *dst, size_t *written) {
    if (!meo_io_wait_ready(id, deadline)) return MEO_IO_TIMEOUT;
    unsigned char *bytes = meo_io_resolve(dst);
    return bytes ? meo_io_receive(id, bytes, dst->length, written) : MEO_IO_GONE;
}

static int meo_io_active(MeoIoOperation *op) {
    meo_lock();
    int active = op->phase != MEO_IO_CANCELLED && !meo_closing;
    meo_unlock();
    return active;
}

#ifdef ASYNC_BACKEND_PROBE
static void meo_probe_before_work(MeoIoOperation *job);
#endif

#ifdef _WIN32
static DWORD WINAPI meo_io_worker(void *unused) {
#else
static void *meo_io_worker(void *unused) {
#endif
    MeoIoPool *pool = unused;
    meo_heap = &meo_io_heap;
    meo_lock();
    for (;;) {
        while (!pool->head && !meo_closing) meo_wait();
        if (!pool->head) break;
        MeoIoOperation *job = pool->head;
        if (!meo_io_remove_locked(pool, job, 1)) abort();
        ++pool->busy;
        if (pool->head) {
            meo_io_arm_relief_locked(pool);
            if (pool->relief_at) meo_signal();
        }
        meo_unlock();
#ifdef ASYNC_BACKEND_PROBE
        meo_probe_before_work(job);
#endif
        /* Cancellation can win after dequeue. The worker still owes the
           terminal acknowledgement even when it skips the host call. */
        if (meo_io_active(job)) pool->run(job);
        else meo_io_complete(job->backend, job->id, 0, 1);
        meo_lock();
        --pool->busy;
        pool->relief_at = 0;
    }
    --pool->running;
    meo_signal();
    meo_unlock();
    return 0;
}

static unsigned long meo_io_start_worker_locked(MeoIoPool *pool) {
    if (pool->started >= pool->limit || pool->started >= MEO_IO_WORKERS) return 0;
    MeoThread *thread = &pool->threads[pool->started];
#ifdef _WIN32
    *thread = CreateThread(NULL, 0, meo_io_worker, pool, 0, NULL);
    if (!*thread) return GetLastError();
#else
    int error = pthread_create(thread, NULL, meo_io_worker, pool);
    if (error) return (unsigned long)error;
#endif
    ++pool->started;
    ++pool->running;
    return 0;
}

static void meo_io_join(MeoIoPool *pool) {
    uint64_t deadline = meo_deadline_after(MEO_SHUTDOWN_WARNING_MS);
    int warned = 0;
    meo_lock();
    while (pool->running) {
        if (warned) { meo_wait(); continue; }
        if (meo_millis() < deadline) { meo_io_sleep_locked(deadline); continue; }
        warned = 1;
        meo_unlock();
        fputs("MEO still waiting for blocking workers\n", stderr);
        meo_lock();
        meo_io_report_locked();
    }
    meo_unlock();
    for (unsigned i = 0; i < pool->started; ++i) {
#ifdef _WIN32
        if (WaitForSingleObject(pool->threads[i], INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(pool->threads[i])) abort();
#else
        if (pthread_join(pool->threads[i], NULL)) abort();
#endif
    }
    if (pool->head || pool->tail || pool->busy || pool->relief_at) abort();
}

static MeoIoRequest meo_io_request(MeoIoOperation *op) {
    return (MeoIoRequest){op->id, meo_io_bytes(op), op->capacity, op->input_size};
}

/* Providers that fail without setting a native code report zero. */
static void meo_io_clear_error(void) {
#ifdef _WIN32
    SetLastError(0);
#else
    errno = 0;
#endif
}

static unsigned long meo_io_native_error(void) {
#ifdef _WIN32
    return GetLastError();
#else
    return (unsigned long)errno;
#endif
}

/* A blocking adapter borrows the bytes only for the duration of work.
   The worker publishes after return, including on failure or cancellation. */
static void meo_io_run_work(MeoIoOperation *op) {
    MeoIoBackend *backend = op->backend;
    MeoIoRequest request = meo_io_request(op);
    size_t written = 0;
    meo_io_clear_error();
    int failed = !backend->work(backend->context, request, &written);
    unsigned long code = failed ? meo_io_native_error() : 0;
    meo_io_publish(backend, request.id, written, failed, code);
}

static int meo_io_register(MeoIoBackend *backend) {
    if (!meo_isolate || !backend || !backend->limit || backend->name || backend->header ||
        backend->prepaid || backend->local_ack || backend->await_disarm || backend->dispose) return 0;
    if (backend->mode == MEO_IO_BLOCKING) {
        if (backend->submit || !backend->work || !backend->pool.threads ||
            backend->pool.reserve > 1 || backend->pool.limit <= backend->pool.reserve)
            return 0;
    } else if ((backend->mode != MEO_IO_COMPLETION && backend->mode != MEO_IO_READINESS) ||
               !backend->submit || backend->work || !backend->drain) return 0;
    meo_lock();
    if (meo_closing || meo_isolate_stopping() || meo_io_registered_locked(backend)) {
        meo_unlock();
        return 0;
    }
    /* Keep one scheduler worker available to monitor even a blocking
       drain hook. Shutdown must never need to allocate a new thread. */
    if (meo_io_last_backend == UINT64_MAX || (!meo_worker_count && !meo_choose_worker_locked())) {
        meo_unlock();
        return 0;
    }
    backend->number = ++meo_io_last_backend;
    if (backend->mode == MEO_IO_BLOCKING) backend->pool.run = meo_io_run_work;
    meo_io_install(backend);
    meo_unlock();
    return 1;
}

/* A taken job can finish as soon as the queue lock is released. */
static MeoIoResult meo_io_schedule(MeoIoOperation *op, unsigned long *native_code) {
    MeoIoBackend *backend = op->backend;
    MeoIoResult status = MEO_IO_ACCEPTED;
    meo_lock();
    if (meo_closing || meo_isolate_stopping()) status = MEO_IO_STOPPED;
    else if (backend->mode == MEO_IO_BLOCKING) {
        MeoIoPool *pool = &backend->pool;
        if (pool->started < pool->limit - pool->reserve)
            *native_code = meo_io_start_worker_locked(pool);
        if (*native_code) status = MEO_IO_FAILED;
        else meo_io_enqueue_locked(pool, op);
    }
    meo_unlock();
    return status;
}

/* Scoped blocking jobs hand off from ID cancellation to record disposal.
   The ID lives in this frame only while the wait can unwind through it.
   A non-null result leaves the caller's guard owning the claimed record. */
static MeoIoResult meo_io_run_scoped(MeoIoOperation **slot, MeoOwner *guard,
                                   uint64_t deadline, MeoNativeBuffer *errors) {
    MeoIoOperation *op = *slot;
    MeoIoBackend *backend = op->backend;
    uint64_t id = op->id;
    *slot = NULL;
    unsigned long error = 0;
    meo_track_value(guard, &id, meo_io_cancel, NULL);
    MeoIoResult status = meo_io_schedule(op, &error);
    if (status != MEO_IO_ACCEPTED) {
        meo_io_abandon(id);
    } else if (!meo_io_wait_ready(id, deadline)) {
        status = MEO_IO_TIMEOUT;
    } else {
        status = meo_io_claim(id, backend, slot);
        if (status == MEO_IO_GONE) meo_io_cancel(&id);
        else if (!*slot) abort();
    }
    meo_disarm_owner(guard);
    if (*slot) meo_track_value(guard, *slot, meo_io_free, NULL);
    else meo_co_checkpoint();
    /* Submission failure precedes any suspension or worker access. */
    if (status == MEO_IO_FAILED && !*slot && error && errors) {
        memset(errors->bytes, 0, errors->length);
        for (unsigned i = 0; i < 4; ++i) errors->bytes[i] = (uint8_t)(error >> (8 * i));
    }
    return status;
}

/* Input is snapshotted before submission. The caller keeps the ID slot
   and guard in scope through receive. Rejection cannot retain access. */
static MeoIoResult meo_io_submit_code(MeoIoBackend *backend, const void *input, size_t bytes,
                                     size_t capacity, uint64_t *id, MeoOwner *guard,
                                     unsigned long *native_code) {
    *native_code = 0;
    if (!id) return MEO_IO_INVALID;
    *id = 0;
    if (!backend || (!backend->submit && !backend->work) || !guard || !meo_isolate ||
        !meo_current || bytes > capacity || (bytes && !input))
        return MEO_IO_INVALID;
    meo_co_checkpoint();
    meo_require_outside_atomic();
    if (meo_current->co.outcome || meo_current->co.finally_depth) return MEO_IO_STOPPED;
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(backend, capacity, NULL, &op);
    if (!op) return status;
    *id = op->id;
    meo_track_value(guard, id, meo_io_cancel, NULL);
    op->input_size = bytes;
    if (!meo_io_copy(meo_io_bytes(op), capacity, input, bytes)) abort();
    status = meo_io_schedule(op, native_code);
    /* No adapter calls under the scheduler lock. Completion can be inline. */
    if (status == MEO_IO_ACCEPTED && backend->submit) {
        MeoReleaseErrors saved = meo_release_save();
        meo_io_clear_error();
        if (!backend->submit(backend->context, meo_io_request(op))) {
            *native_code = meo_io_native_error();
            status = MEO_IO_REJECTED;
        }
        meo_release_restore(saved);
    }
    if (status != MEO_IO_ACCEPTED) {
        meo_io_abandon(*id);
        meo_disarm_owner(guard);
        *id = 0;
    }
    return status;
}

static MeoIoResult meo_io_submit(MeoIoBackend *backend, const void *input, size_t bytes,
                                size_t capacity, uint64_t *id, MeoOwner *guard) {
    unsigned long ignored;
    return meo_io_submit_code(backend, input, bytes, capacity, id, guard, &ignored);
}

/* Scheduler turns have ended. Worker zero remains available for diagnostics
   while the entry thread runs stop and drain outside the scheduler lock. */
static void meo_io_monitor_locked(void) {
    uint64_t deadline = meo_deadline_after(MEO_SHUTDOWN_WARNING_MS);
    while (!meo_io_drained && meo_millis() < deadline) meo_io_sleep_locked(deadline);
    if (meo_io_drained) return;
    meo_unlock();
    fputs("MEO still waiting for asynchronous backend shutdown\n", stderr);
    meo_lock();
    meo_io_report_locked();
}

static void meo_io_stop_backends(void) {
#ifdef MEO_SHUTDOWN_TRACE
    meo_io_progress(NULL, "admission stopped", 0);
#endif
    for (MeoIoBackend *b = meo_io_backends; b; b = b->next)
        if (b->stop) {
            meo_io_progress(b, "stop", 0);
            b->stop(b->context);
        }
}

/* Drain covers callbacks already in flight, even after the last notice. */
static void meo_io_drain_backends(void) {
    while (meo_io_backends) {
        MeoIoBackend *b = meo_io_backends;
        meo_io_progress(b, "join/drain", 0);
        if (b->mode == MEO_IO_BLOCKING) meo_io_join(&b->pool);
        if (b->drain) b->drain(b->context);
        meo_io_progress(b, "acknowledgement", 0);
        meo_lock();
        while (b->pending) meo_wait();
        if (b->bytes) abort();
#ifdef MEO_SHUTDOWN_TRACE
        meo_unlock();
        meo_io_progress(b, "acknowledged", 0);
        meo_lock();
#endif
        meo_io_active_backend = NULL;
        meo_io_shutdown_stage = NULL;
        meo_unlock();
        meo_io_backends = b->next;
        b->next = NULL;
    }
}

#endif
