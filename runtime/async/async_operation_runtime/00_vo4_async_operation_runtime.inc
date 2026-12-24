#ifdef VO4_ASYNC_OPERATIONS

/* Only the owning worker touches a parked task. */
#include <string.h>
#include <limits.h>

typedef enum { VO_IO_PENDING, VO_IO_ARMED, VO_IO_READY, VO_IO_CANCELLED } VoIoPhase;
typedef enum { VO_IO_STALE, VO_IO_EARLY, VO_IO_NOTIFY, VO_IO_DISCARDED } VoIoNotice;
typedef enum {
    VO_IO_ACCEPTED, VO_IO_REJECTED, VO_IO_BUSY, VO_IO_STOPPED, VO_IO_NOMEM,
    VO_IO_INVALID, VO_IO_CLOSED, VO_IO_WAIT, VO_IO_COMMITTED, VO_IO_FAILED,
    VO_IO_GONE, VO_IO_TIMEOUT
} VoIoResult;

#ifndef VO4_IO_REQUESTS
#define VO4_IO_REQUESTS 1024
#endif
#ifndef VO4_IO_BYTES
#define VO4_IO_BYTES (64 * 1024 * 1024)
#endif
#ifndef VO4_IO_RELIEF_MS
#define VO4_IO_RELIEF_MS 50
#endif
#if VO4_IO_RELIEF_MS < 0
#error Invalid blocking pool relief delay
#endif
#ifndef VO4_IO_WORKERS
#define VO4_IO_WORKERS 8
#endif
#if VO4_IO_REQUESTS < 1 || VO4_IO_REQUESTS > SIZE_MAX || VO4_IO_BYTES < 1 || VO4_IO_BYTES > SIZE_MAX || VO4_IO_WORKERS < 1 || VO4_IO_WORKERS > UINT_MAX
#error Invalid asynchronous operation limits
#endif

/* Leave a quarter for peers. Round the share down without overflowing,
   but keep a one-unit process budget usable. */
#define VO4_IO_DEFAULT_SHARE(n) ((n) == 1 ? 1 : (n) - (n) / 4 - ((n) % 4 != 0))
#ifndef VO4_IO_ISOLATE_REQUESTS
#define VO4_IO_ISOLATE_REQUESTS VO4_IO_DEFAULT_SHARE(VO4_IO_REQUESTS)
#endif
#ifndef VO4_IO_ISOLATE_BYTES
#define VO4_IO_ISOLATE_BYTES VO4_IO_DEFAULT_SHARE(VO4_IO_BYTES)
#endif
#if VO4_IO_ISOLATE_REQUESTS < 1 || VO4_IO_ISOLATE_REQUESTS > VO4_IO_REQUESTS || VO4_IO_ISOLATE_BYTES < 1 || VO4_IO_ISOLATE_BYTES > VO4_IO_BYTES
#error Invalid per-isolate asynchronous limits
#endif

/* Only native counters survive isolate shutdown. The last refund owns
   disposal after detach, even for late foreign callback acknowledgements. */
typedef struct VoIoBudget {
    size_t slots, bytes;
    int detached;
} VoIoBudget;

static void vo_io_detach_budget_locked(VoIsolate *owner) {
    VoIoBudget *b = owner->io_budget;
    owner->io_budget = NULL;
    if (!b) return;
    b->detached = 1;
    if (!b->slots && !b->bytes) vo_heap_free(b);
}

/* Process-wide reservations include admissions in progress and revoked
   work until disposal. No waiting for quota while holding another slot. */
static size_t vo_io_requests, vo_io_buffer_bytes;
static int vo_io_reserve_locked(VoIoBudget *b, size_t slots, size_t bytes) {
    if (slots > VO4_IO_REQUESTS - vo_io_requests || bytes > VO4_IO_BYTES - vo_io_buffer_bytes)
        return 0;
    if (b) {
        if (slots > VO4_IO_ISOLATE_REQUESTS - b->slots || bytes > VO4_IO_ISOLATE_BYTES - b->bytes) return 0;
        b->slots += slots;
        b->bytes += bytes;
    }
    vo_io_requests += slots;
    vo_io_buffer_bytes += bytes;
    return 1;
}

static void vo_io_refund_locked(VoIoBudget *b, size_t slots, size_t bytes) {
    if (b) {
        if (slots > b->slots || bytes > b->bytes) abort();
        b->slots -= slots;
        b->bytes -= bytes;
        if (b->detached && !b->slots && !b->bytes) vo_heap_free(b);
    }
    if (slots > vo_io_requests || bytes > vo_io_buffer_bytes) abort();
    vo_io_requests -= slots;
    vo_io_buffer_bytes -= bytes;
}

typedef struct VoIoOperation VoIoOperation;

/* Native-only retirement record. Workers never follow a managed owner.
   The scheduler lock serializes admission, detach and final completion. */
typedef struct VoIoLifetime {
    struct VoIoLifetime *next;
    VoIsolate *owner;
    size_t pending;
    void *retired;
    void (*release)(void *);
    int64_t (*release_status)(void *);
} VoIoLifetime;

/* Private adapters live through scheduler shutdown. Backends get a
   by-value ticket, never a task, owner, registry node or stack pointer. */
typedef struct VoIoBackend VoIoBackend;
typedef struct {
    uint64_t id;
    unsigned char *data;
    size_t capacity, input_size;
} VoIoRequest;

typedef struct {
    VoThread *threads;
    unsigned limit, started, running, busy;
    unsigned reserve; /* Last slot is for a stalled queue only. */
    uint64_t relief_at;
    VoIoOperation *head, *tail;
    void (*run)(VoIoOperation *);
} VoIoPool;

typedef enum { VO_IO_READINESS, VO_IO_COMPLETION, VO_IO_BLOCKING } VoIoMode;

struct VoIoBackend {
    VoIoMode mode;
    size_t limit;
    void *context;
    int (*submit)(void *, VoIoRequest);
    int (*work)(void *, VoIoRequest, size_t *);
    void (*cancel)(void *, uint64_t);
    void (*stop)(void *);
    void (*drain)(void *);
    VoIoPool pool;
    /* Built-in policies are immutable after installation. A custom record
       embeds the common header and owns its result through disposal. */
    const char *name;
    size_t header, byte_limit;
    void (*dispose)(VoIoOperation *);
    int local_ack, prepaid, await_disarm;
    /* Registry fields protected by the scheduler lock. */
    VoIoBackend *next;
    size_t pending, bytes;
    uint64_t number;
};

typedef struct {
    VoIoLifetime *life;
    void *handle;
} VoIoLease;

struct VoIoOperation {
    VoIoBudget *budget;
    VoIoLease *leases;
    size_t lease_count;
    VoIoBackend *backend;
    VoIoOperation *queued_next;
    /* Only the first job of an isolate carries the FIFO and rotation links. */
    VoIoOperation *queue_tail, *next_owner;
    VoIsolate *owner;
    VoIoLifetime *lifetime;
    struct VoIoOperation *next;
    uint64_t id, started_ms;
    VoIoPhase phase;
    VoIsolate *notify;
    size_t capacity, transferred, input_size, charged;
    VoIoResult result;
    unsigned long native_code;
};

static VoIoBackend vo_io_native = {.name = "native", .mode = VO_IO_COMPLETION, .limit = VO4_IO_REQUESTS};
static VoIoBackend *vo_io_backends;

static int vo_io_registered_locked(VoIoBackend *backend) {
    for (VoIoBackend *b = vo_io_backends; b; b = b->next)
        if (b == backend) return 1;
    return 0;
}

/* Install static providers before scheduling, or under the pool lock. */
static void vo_io_install(VoIoBackend *backend) {
    if (vo_io_registered_locked(backend) || !backend->limit || backend->pending || backend->bytes)
        abort();
    backend->next = vo_io_backends;
    vo_io_backends = backend;
}
static VoHeap vo_io_heap;
static VoIoOperation *vo_io_pending;
static uint64_t vo_io_last_id, vo_io_last_backend;
static int vo_io_drained, vo_io_monitor_required;
static VoIoBackend *vo_io_active_backend;
static size_t vo_io_provider;
static const char *vo_io_shutdown_stage;
static uint64_t vo_io_stage_start;
#ifdef VO4_SHUTDOWN_TRACE
static size_t vo_io_cancel_count, vo_io_dispose_count;
#endif
static void vo_io_progress(VoIoBackend *backend, const char *stage, size_t provider) {
    vo_lock();
    vo_io_active_backend = backend;
    vo_io_shutdown_stage = stage;
    vo_io_provider = provider;
    vo_io_stage_start = vo_millis();
#ifdef VO4_SHUTDOWN_TRACE
    size_t cancelled = vo_io_cancel_count, disposed = vo_io_dispose_count;
    size_t pending = vo_io_requests, bytes = vo_io_buffer_bytes;
    uint64_t stamp = vo_io_stage_start;
#endif
    vo_unlock();
#ifdef VO4_SHUTDOWN_TRACE
    fprintf(stderr, "VO4 %llu ms %s provider #%zu cancelled %zu disposed %zu requests %zu bytes %zu\n",
            (unsigned long long)stamp, stage, provider, cancelled, disposed, pending, bytes);
    fflush(stderr);
#endif
}
static VoWorker *vo_choose_worker_locked(void);

/* Snapshot under the lock. Never print while holding it or retain a record
   across unlock. Keep the diagnostic bounded even under memory pressure. */
static void vo_io_report_locked(void) {
    struct { uint64_t id, backend, age; const char *kind, *state; } rows[8];
    size_t count = 0, total = 0;
    uint64_t now = vo_millis();
    for (VoIoOperation *op = vo_io_pending; op; op = op->next) {
        ++total;
        if (count == sizeof(rows) / sizeof(rows[0])) continue;
        VoIoBackend *b = op->backend;
        rows[count].id = op->id;
        rows[count].backend = b->number;
        rows[count].kind = b->name ? b->name :
                           b->mode == VO_IO_BLOCKING ? "blocking" :
                           b->mode == VO_IO_READINESS ? "readiness" : "completion";
        rows[count].age = now - op->started_ms;
        rows[count].state = op->phase == VO_IO_READY ? "awaiting delivery" :
                            op->phase == VO_IO_CANCELLED ? "awaiting acknowledgement" : "outstanding";
        ++count;
    }
    const char *stage = vo_io_shutdown_stage;
    size_t provider = vo_io_provider;
    uint64_t elapsed = now - vo_io_stage_start;
    VoIoBackend *active = vo_io_active_backend;
    size_t bytes = active ? active->bytes : 0, pending = active ? active->pending : 0;
    uint64_t number = active ? active->number : 0;
    if (stage) {
        vo_unlock();
        fprintf(stderr, "VO4 shutdown %s backend #%llu provider #%zu age %llu ms pending %zu bytes %zu\n",
                stage, (unsigned long long)number, provider, (unsigned long long)elapsed, pending, bytes);
        vo_lock();
    }
    if (!total) return;
    vo_unlock();
    fprintf(stderr, "VO4 outstanding asynchronous operations: %zu\n", total);
    for (size_t i = 0; i < count; ++i)
        fprintf(stderr, "VO4 %s backend #%llu operation #%llu age %llu ms: %s\n",
                rows[i].kind, (unsigned long long)rows[i].backend, (unsigned long long)rows[i].id,
                (unsigned long long)rows[i].age, rows[i].state);
    vo_lock();
}

static int vo_io_resource_busy(VoNativeResource *resource) {
    vo_lock();
    int busy = resource->lifetime && resource->lifetime->pending;
    vo_unlock();
    return busy;
}

/* Worker admission rotates nonempty isolate FIFOs under the scheduler
   lock. All jobs already hold their normal request and byte reservations. */
static void vo_io_append_owner_locked(VoIoPool *pool, VoIoOperation *first) {
    if (pool->tail) pool->tail->next_owner = first;
    else pool->head = first;
    pool->tail = first;
}

static void vo_io_arm_relief_locked(VoIoPool *pool) {
    if (VO4_IO_RELIEF_MS && pool->reserve && pool->busy == pool->limit - 1 &&
        pool->started == pool->busy && pool->started < VO4_IO_WORKERS && !vo_closing) {
        pool->relief_at = vo_deadline_after(VO4_IO_RELIEF_MS);
    }
}

static void vo_io_enqueue_locked(VoIoPool *pool, VoIoOperation *op) {
    if (!pool->head) vo_io_arm_relief_locked(pool);
    VoIoOperation *first = pool->head;
    while (first && first->owner != op->owner) first = first->next_owner;
    if (first) {
        first->queue_tail->queued_next = op;
        first->queue_tail = op;
    } else {
        op->queue_tail = op;
        vo_io_append_owner_locked(pool, op);
    }
    vo_signal();
}

/* Cancellation preserves the owner's place. Only a dispatch spends a turn. */
static int vo_io_remove_locked(VoIoPool *pool, VoIoOperation *op, int dispatch) {
    VoIoOperation **link = &pool->head, *prev = NULL;
    while (*link && (*link)->owner != op->owner) {
        prev = *link;
        link = &prev->next_owner;
    }
    VoIoOperation *first = *link;
    if (!first) return 0;
    if (first != op) {
        VoIoOperation *before = first;
        while (before && before->queued_next != op) before = before->queued_next;
        if (!before) return 0; /* already running */
        before->queued_next = op->queued_next;
        if (first->queue_tail == op) first->queue_tail = before;
    } else {
        VoIoOperation *next = op->queued_next;
        if (next) next->queue_tail = op->queue_tail;
        if (next && !dispatch) {
            next->next_owner = op->next_owner;
            *link = next;
            if (pool->tail == op) pool->tail = next;
        } else {
            *link = op->next_owner;
            if (pool->tail == op) pool->tail = prev;
            if (next) vo_io_append_owner_locked(pool, next);
        }
    }
    if (!pool->head) pool->relief_at = 0;
    op->queued_next = op->queue_tail = op->next_owner = NULL;
    return 1;
}

static void vo_io_free(void *record);

/* Only the party unlinking a record can dispose of it. Otherwise the
   final backend notification inherits that responsibility. */
static int vo_io_revoke_locked(VoIoOperation **link, int quiescent) {
    VoIoOperation *op = *link;
    int queued = op->backend->mode == VO_IO_BLOCKING &&
                 vo_io_remove_locked(&op->backend->pool, op, 0);
    op->notify = op->owner = NULL;
    if (quiescent || op->phase == VO_IO_READY || queued) {
        *link = op->next;
        return 1;
    }
    op->phase = VO_IO_CANCELLED;
    return 0;
}

/* Logical close has already invalidated the slot and its views. */
static int vo_io_uses(const VoIoOperation *op, const VoIoLifetime *life) {
    if (op->lifetime == life) return 1;
    for (size_t i = 0; i < op->lease_count; ++i)
        if (op->leases[i].life == life) return 1;
    return 0;
}

static int vo_io_defer_release(VoNativeResource *resource, void *handle) {
    vo_lock();
    VoIoLifetime *life = resource->lifetime;
    resource->lifetime = NULL;
    if (life->owner != vo_isolate || life->retired) abort();
    if (!life->pending) {
        vo_unlock();
        vo_heap_free(life);
        return 0;
    }
    life->retired = handle;
    life->release = resource->release;
    life->release_status = resource->release_status;
    ++life->owner->retiring;
    /* Revoke delivery even if the caller has not yet installed a wait.
       Completed buffers can go now. A backend still writing keeps its
       buffer until the first terminal notice, including after cancellation. */
    VoIoOperation *ready = NULL;
    VoIoOperation **link = &vo_io_pending;
    while (*link) {
        VoIoOperation *op = *link;
        if (!vo_io_uses(op, life)) { link = &op->next; continue; }
        if (vo_io_revoke_locked(link, 0)) {
            op->next = ready;
            ready = op;
        } else {
            link = &op->next;
        }
    }
    vo_notify_locked(life->owner);
    vo_unlock();
    while (ready) {
        VoIoOperation *op = ready;
        ready = ready->next;
        vo_io_free(op);
    }
    return 1;
}

/* Last completion only queues work. Release callbacks run outside the lock
   on the original isolate after both delivery and backend access end. */
static void vo_io_retire(VoIoLifetime *life) {
    if (!life) return;
    vo_lock();
    if (!life->pending) abort();
    if (!--life->pending && life->retired) {
        life->next = life->owner->releases;
        life->owner->releases = life;
        vo_notify_locked(life->owner);
    }
    vo_unlock();
}

static void vo_io_drain_releases(void) {
    vo_lock();
    VoIoLifetime *list = vo_isolate->releases;
    vo_isolate->releases = NULL;
    vo_unlock();
    while (list) {
        VoIoLifetime *life = list;
        list = life->next;
        VoNativeResource retired = {.handle = life->retired, .release = life->release,
                                     .release_status = life->release_status};
        vo_native_resource_release((VoObject *)&retired);
        vo_heap_free(life);
        --vo_isolate->retiring;
    }
}

static int vo_io_charge_locked(VoIoBudget *budget, VoIoBackend *backend, size_t slots, size_t bytes) {
    if ((backend->byte_limit && bytes > backend->byte_limit - backend->bytes) ||
        !vo_io_reserve_locked(budget, slots, bytes)) return 0;
    backend->bytes += bytes;
    return 1;
}

/* Dynamic result storage shares the original request and its refund. */
static int vo_io_grow_locked(VoIoOperation *op, size_t bytes) {
    if (!vo_io_charge_locked(op->budget, op->backend, 0, bytes)) return 0;
    op->charged += bytes;
    return 1;
}

static void vo_io_refund_operation_locked(VoIoBudget *budget, VoIoBackend *backend, size_t bytes) {
    if (!backend->pending || bytes > backend->bytes) abort();
    vo_io_refund_locked(budget, !backend->prepaid, bytes);
    backend->bytes -= bytes;
    if (!--backend->pending && vo_closing) vo_signal();
}

static void vo_io_free(void *record) {
    VoReleaseErrors saved = vo_release_save();
    VoIoOperation *op = record;
    VoIoLifetime *life = op->lifetime;
    VoIoBackend *backend = op->backend;
    size_t charged = op->charged;
    VoIoBudget *budget = op->budget;
    if (backend->dispose) backend->dispose(op);
    for (size_t i = 0; i < op->lease_count; ++i)
        vo_io_retire(op->leases[i].life);
    vo_heap_free(op);
    vo_io_retire(life);
    vo_lock();
    vo_io_refund_operation_locked(budget, backend, charged);
#ifdef VO4_SHUTDOWN_TRACE
    ++vo_io_dispose_count;
#endif
    vo_unlock();
    vo_release_restore(saved);
}

static VoIoOperation **vo_io_find_locked(uint64_t id) {
    VoIoOperation **link = &vo_io_pending;
    while (*link && (*link)->id != id)
        link = &(*link)->next;
    return link;
}

/* Backend-visible bytes belong to the operation heap. Owner-only staging
   stays charged to its isolate. Neither stores managed data. */
static void *vo_io_allocate(VoHeap *heap, size_t header, size_t capacity) {
    if (capacity > SIZE_MAX - header) return NULL;
    VoHeap *saved = vo_heap;
    vo_heap = heap;
    void *storage = vo_heap_allocate(header + capacity, header != 0);
    vo_heap = saved;
    return storage;
}

/* Only the admitting isolate creates its counter. Equal limits need none. */
static int vo_io_prepare_budget(void) {
#if VO4_IO_ISOLATE_REQUESTS < VO4_IO_REQUESTS || VO4_IO_ISOLATE_BYTES < VO4_IO_BYTES
    if (!vo_isolate->io_budget) {
        vo_isolate->io_budget = vo_io_allocate(&vo_io_heap, sizeof(VoIoBudget), 0);
        if (!vo_isolate->io_budget) return 0;
    }
#endif
    return 1;
}

/* Standalone staging and retained queues use the same reservation path
   as records. Register the cleanup guard before any fallible follow-up. */
static void vo_io_refund(size_t slots, size_t bytes) {
    vo_lock();
    vo_io_refund_locked(vo_isolate->io_budget, slots, bytes);
    vo_unlock();
}

static void *vo_io_stage(VoHeap *heap, unsigned slots, size_t header, size_t capacity,
                         const char *failure) {
    if (!vo_io_prepare_budget()) vo_out_of_memory(failure);
    vo_lock();
    int reserved = !vo_closing && !vo_isolate_stopping() && vo_io_reserve_locked(vo_isolate->io_budget, slots, capacity);
    vo_unlock();
    if (!reserved) { vo_co_checkpoint(); return NULL; }
    void *data = vo_io_allocate(heap, header, capacity);
    if (!data) {
        vo_io_refund(slots, capacity);
        vo_out_of_memory(failure);
    }
    return data;
}

static unsigned char *vo_io_bytes(VoIoOperation *op) {
    return op && op->capacity ? (unsigned char *)(op + 1) : NULL;
}

/* Validate the entire copy before modifying any byte. */
static int vo_io_copy(void *dst, size_t capacity, const void *src, size_t bytes) {
    if (bytes > capacity || (bytes && (!src || !dst))) return 0;
    if (bytes) memcpy(dst, src, bytes);
    return 1;
}

static int vo_io_range(const VoNativeBuffer *buffer, size_t offset, size_t length) {
    return buffer && buffer->bytes && buffer->view_epoch != UINT64_MAX &&
           offset <= buffer->length && length <= buffer->length - offset;
}

/* Only the suspended owner keeps this weak identity. Never give it to a
   provider or cache a pointer into a mutable buffer across a stack switch. */
typedef struct {
    VoWeakControl *volatile identity;
    VoIsolate *owner;
    uint64_t epoch;
    size_t offset, length;
} VoIoDestination;

static int vo_io_capture(VoIoDestination *dst, VoOwner *guard, VoNativeBuffer *buffer,
                         size_t offset, size_t length) {
    if (!vo_isolate || !vo_io_range(buffer, offset, length)) return 0;
    *dst = (VoIoDestination){NULL, vo_isolate, buffer->view_epoch, offset, length};
    vo_track_weak(guard, &dst->identity);
    dst->identity = vo_weak_from_owner(&buffer->header);
    return 1;
}

static unsigned char *vo_io_resolve(const VoIoDestination *dst) {
    if (dst->owner != vo_isolate) return NULL;
    VoNativeBuffer *buffer = (VoNativeBuffer *)vo_weak_target(dst->identity);
    if (!vo_io_range(buffer, dst->offset, dst->length) || buffer->view_epoch != dst->epoch)
        return NULL;
    return buffer->bytes + dst->offset;
}

/* The backend may use the buffer until its first terminal notification.
   Only the non-reused ID may appear in subsequent notifications. */
/* All operation types reserve capacity before allocation and publish an
   ID only after validating shutdown a second time. */
static VoIoResult vo_io_admit(VoIoBackend *backend, size_t bytes, VoIoLifetime *life,
                              VoIoOperation **out) {
    *out = NULL;
    if (!vo_isolate || !backend) return VO_IO_INVALID;
    size_t header = backend->header ? backend->header : sizeof(VoIoOperation);
    if (header < sizeof(VoIoOperation) || bytes > SIZE_MAX - header ||
        (backend->mode == VO_IO_READINESS && bytes)) return VO_IO_INVALID;
    if (!vo_io_prepare_budget()) return VO_IO_NOMEM;
    VoIoBudget *budget = backend->prepaid && !bytes ? NULL : vo_isolate->io_budget;
    vo_lock();
    VoIoResult status = VO_IO_ACCEPTED;
    if (vo_closing || vo_isolate_stopping() || vo_io_last_id == UINT64_MAX) status = VO_IO_STOPPED;
    else if (!vo_io_registered_locked(backend)) status = VO_IO_INVALID;
    else if (backend->pending >= backend->limit ||
             !vo_io_charge_locked(budget, backend, !backend->prepaid, bytes)) status = VO_IO_BUSY;
    else ++backend->pending;
    vo_unlock();
    if (status != VO_IO_ACCEPTED) return status;

    VoIoOperation *op = vo_io_allocate(&vo_io_heap, header, bytes);
    vo_lock();
    if (vo_closing || vo_isolate_stopping() || vo_io_last_id == UINT64_MAX) status = VO_IO_STOPPED;
    else if (!op) status = VO_IO_NOMEM;
    if (status != VO_IO_ACCEPTED) {
        vo_heap_free(op);
        vo_io_refund_operation_locked(budget, backend, bytes);
        vo_unlock();
        return status;
    }
    op->backend = backend;
    op->charged = bytes;
    op->budget = budget;
    op->owner = vo_isolate;
    op->id = ++vo_io_last_id;
    op->started_ms = vo_millis();
    op->capacity = backend->header ? 0 : bytes;
    op->lifetime = life;
    if (life) ++life->pending;
    op->next = vo_io_pending;
    vo_io_pending = op;
    vo_unlock();
    *out = op;
    return VO_IO_ACCEPTED;
}

static uint64_t vo_io_begin(size_t capacity, unsigned char **buffer) {
    VoIoOperation *op;
    vo_io_admit(&vo_io_native, capacity, NULL, &op);
    *buffer = vo_io_bytes(op);
    return op ? op->id : 0;
}

static uint64_t vo_io_start(VoIoBackend *backend, size_t capacity, unsigned char **buffer) {
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(backend, capacity, NULL, &op);
    if (!op) {
        vo_co_checkpoint();
        if (status == VO_IO_NOMEM) vo_out_of_memory("VO4 operation allocation failed\n");
        return 0;
    }
    if (buffer) *buffer = vo_io_bytes(op);
    return op->id;
}

/* Private backend admission. No user pointer crosses the asynchronous
   boundary. Only the native token and operation storage leave the owner. */
static VoIoResult vo_io_prepare_resource(VoNativeResource *resource, VoIoLifetime **out) {
    if (!vo_isolate || !resource || resource->runtime != vo_active_runtime ||
        resource->provider || resource->dependents) return VO_IO_INVALID;
    if (!resource->handle) return VO_IO_CLOSED;
    if (vo_isolate_stopping() || !vo_current || vo_current->co.cancel_requested) return VO_IO_STOPPED;
    VoIoLifetime *life = resource->lifetime;
    if (life && life->owner != vo_isolate) return VO_IO_INVALID;
    if (!life) {
        life = vo_heap_allocate(sizeof(*life), 1);
        if (!life) return VO_IO_NOMEM;
        life->owner = vo_isolate;
    }
    *out = life;
    return VO_IO_ACCEPTED;
}

static VoIoResult vo_io_bind_resource(VoIoBackend *backend, VoNativeResource *resource,
                                      size_t capacity, VoIoOperation **out, void **handle) {
    *out = NULL;
    *handle = NULL;
    VoIoLifetime *life;
    VoIoResult check = vo_io_prepare_resource(resource, &life);
    if (check != VO_IO_ACCEPTED) return check;
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(backend, capacity, life, &op);
    if (!op) {
        if (!resource->lifetime) vo_heap_free(life);
        return status;
    }
    resource->lifetime = life;
    *out = op;
    *handle = resource->handle;
    return VO_IO_ACCEPTED;
}

static VoIoResult vo_native_resource_admit(VoNativeResource *resource, size_t capacity,
                                            unsigned char **buffer, void **handle, uint64_t *id) {
    VoIoOperation *op;
    VoIoResult status = vo_io_bind_resource(&vo_io_native, resource, capacity, &op, handle);
    *buffer = op ? vo_io_bytes(op) : NULL;
    *id = op ? op->id : 0;
    return status;
}

static uint64_t vo_native_resource_begin_io(VoNativeResource *resource, size_t capacity,
                                             unsigned char **buffer, void **handle) {
    uint64_t id;
    vo_native_resource_admit(resource, capacity, buffer, handle, &id);
    return id;
}

static VoIoNotice vo_io_publish(VoIoBackend *backend, uint64_t id, size_t transferred,
                                 int failed, unsigned long native_code) {
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (!op || op->backend != backend || op->phase == VO_IO_READY) {
        vo_unlock();
        return VO_IO_STALE;
    }
    if (op->phase == VO_IO_CANCELLED) {
        /* A notice cannot acknowledge synchronous withdrawal of a live watch. */
        if (backend->await_disarm && op->owner) {
            vo_unlock();
            return VO_IO_DISCARDED;
        }
        *link = op->next;
        vo_unlock();
        vo_io_free(op);
        return VO_IO_DISCARDED;
    }
    VoIoNotice notice = op->phase == VO_IO_ARMED ? VO_IO_NOTIFY : VO_IO_EARLY;
    op->result = failed ? VO_IO_FAILED : transferred > op->capacity ? VO_IO_INVALID : VO_IO_COMMITTED;
    op->native_code = failed ? native_code : 0;
    op->transferred = transferred;
    op->phase = VO_IO_READY;
    if (op->notify)
        vo_notify_locked(op->notify);
    vo_unlock();
    return notice;
}

static VoIoNotice vo_io_complete(VoIoBackend *backend, uint64_t id, size_t transferred, int failed) {
    return vo_io_publish(backend, id, transferred, failed, 0);
}

static VoIoNotice vo_io_finish(uint64_t id, size_t transferred, int failed) {
    return vo_io_complete(&vo_io_native, id, transferred, failed);
}

/* Once unlinked, only the disposer may dereference the record. A racing
   terminal publication can free a revoked record before the hook runs. */
static void vo_io_withdraw_locked(VoIoOperation **link, int quiescent) {
    VoIoOperation *op = *link;
    if (!op || !op->owner || op->owner != vo_isolate) return;
    if (op->notify) vo_notify_locked(op->notify);
    VoIoBackend *backend = op->backend;
    uint64_t id = op->id;
    int reclaim = vo_io_revoke_locked(link, quiescent);
    if (!reclaim && !backend->cancel) return;
    vo_unlock();
    if (reclaim) vo_io_free(op);
    else {
        VoReleaseErrors saved = vo_release_save();
        backend->cancel(backend->context, id);
        vo_release_restore(saved);
    }
    vo_lock();
}

static void vo_io_withdraw(uint64_t id, int quiescent) {
    vo_lock();
    vo_io_withdraw_locked(vo_io_find_locked(id), quiescent);
    vo_unlock();
}

/* A cancelled task relinquishes delivery, never the backend's buffer. */
static void vo_io_cancel(void *slot) {
    vo_io_withdraw(*(uint64_t *)slot, 0);
}

/* Only after rejected submission or synchronous unregistration. Any
   later notification must carry the ID alone. */
static void vo_io_abandon(uint64_t id) {
    if (id) vo_io_withdraw(id, 1);
}

static int vo_io_deliverable_locked(const VoIoOperation *op) {
    return op && op->owner == vo_isolate && op->phase != VO_IO_CANCELLED &&
           !(op->lifetime && op->lifetime->retired);
}

/* Claim once under the stop lock. A successful claimant owns the record
   through the non-suspending copy, even if result construction fails. */
static VoIoResult vo_io_claim(uint64_t id, const VoIoBackend *custom, VoIoOperation **out) {
    *out = NULL;
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (!vo_io_deliverable_locked(op) || (op->backend->header ? op->backend : NULL) != custom ||
        vo_isolate_stopping() || vo_current->co.cancel_requested) {
        vo_unlock();
        return VO_IO_GONE;
    }
    if (op->phase != VO_IO_READY) {
        op->phase = VO_IO_ARMED;
        vo_unlock();
        return VO_IO_WAIT;
    }
    *link = op->next;
    *out = op;
    vo_unlock();
    return op->result;
}

static VoIoResult vo_io_receive_code(uint64_t id, void *destination, size_t capacity,
                                     size_t *written, unsigned long *native_code) {
    if (native_code) *native_code = 0;
    VoIoOperation *op;
    VoIoResult result = vo_io_claim(id, NULL, &op);
    if (!op) return result;
    if (native_code) *native_code = op->native_code;
    if (result == VO_IO_COMMITTED) {
        if (!written || !vo_io_copy(destination, capacity, vo_io_bytes(op), op->transferred))
            result = VO_IO_INVALID;
        else
            *written = op->transferred;
    }
    vo_io_free(op);
    return result;
}

static VoIoResult vo_io_receive(uint64_t id, void *destination, size_t capacity, size_t *written) {
    return vo_io_receive_code(id, destination, capacity, written, NULL);
}

typedef struct VoIoWait {
    struct VoIoWait *next, **previous;
    VoTask *task;
    VoIsolate *job;
    uint64_t id, deadline;
    int expired;
} VoIoWait;

/* One sorted list per pinned scheduler thread, including the entry thread.
   UINT64_MAX means completion only; ID zero means deadline only. */
static VO4_RUNTIME_THREAD_LOCAL VoIoWait *vo_io_waits;

#ifdef ASYNC_OPERATION_PROBE
static VO4_RUNTIME_THREAD_LOCAL unsigned vo_io_timed_sleeps;
#endif

static unsigned long vo_io_start_worker_locked(VoIoPool *pool);

/* Reuse scheduler sleeps. One attempt per stall, even if thread creation
   fails. Existing workers retain the queue and all accepted reservations. */
static uint64_t vo_io_deadline_locked(void) {
    uint64_t next = vo_io_waits ? vo_io_waits->deadline : UINT64_MAX;
    if (!vo_io_pending && next == UINT64_MAX) return next;
    uint64_t now = vo_millis();
    if (VO4_IO_RELIEF_MS && !vo_closing && vo_io_pending) {
        for (VoIoBackend *b = vo_io_backends; b; b = b->next) {
            VoIoPool *pool = &b->pool;
            if (b->mode != VO_IO_BLOCKING || !pool->relief_at) continue;
            if (pool->relief_at <= now) {
                pool->relief_at = 0;
                if (pool->head) (void)vo_io_start_worker_locked(pool);
            } else if (pool->relief_at < next) next = pool->relief_at;
        }
    }
    /* Queue the entire due prefix in deadline order, once per isolate. */
    for (VoIoWait *w = vo_io_waits; w && w->deadline <= now; w = w->next)
        vo_notify_locked(w->job);
    return next;
}

static void vo_io_sleep_locked(uint64_t deadline) {
    if (deadline == UINT64_MAX) {
        vo_wait();
        return;
    }
    uint64_t now = vo_millis();
    if (deadline > now) {
#ifdef ASYNC_OPERATION_PROBE
        ++vo_io_timed_sleeps;
#endif
        vo_wait_ms(deadline - now);
    }
}

static int vo_io_register_locked(VoIoWait *wait) {
    if (wait->id) {
        VoIoOperation *op = *vo_io_find_locked(wait->id);
        if (!vo_io_deliverable_locked(op) || op->phase == VO_IO_READY)
            return 0;
        if (op->notify) abort();
        op->phase = VO_IO_ARMED;
        op->notify = wait->job;
    }
    VoIoWait **link = &vo_io_waits;
    while (*link && (*link)->deadline <= wait->deadline)
        link = &(*link)->next;
    wait->previous = link;
    wait->next = *link;
    if (wait->next) wait->next->previous = &wait->next;
    *link = wait;
    wait->task->io_wait = wait;
    return 1;
}

static void vo_io_detach_locked(VoIoWait *wait, VoIoOperation *op) {
    if (wait->job != vo_isolate || wait->task->io_wait != wait) abort();
    *wait->previous = wait->next;
    if (wait->next) wait->next->previous = wait->previous;
    wait->task->io_wait = NULL;
    if (op) op->notify = NULL;
}

/* Registered and queued work can be withdrawn now. Local watches still
   need their guard to unregister before acknowledging final access. */
static void vo_io_cancel_wait_locked(VoIoWait *wait, VoIoOperation **link) {
    VoIoOperation *op = link ? *link : NULL;
    vo_io_detach_locked(wait, op);
    if (!op || op->owner != vo_isolate) return;
#ifdef VO4_SHUTDOWN_TRACE
    ++vo_io_cancel_count;
#endif
    if (!op->backend->local_ack || (op->phase == VO_IO_READY && !op->backend->await_disarm))
        vo_io_withdraw_locked(link, 0);
    else
        op->phase = VO_IO_CANCELLED;
}

static void vo_io_unwait(VoTask *task) {
    vo_lock();
    VoIoWait *wait = task->io_wait;
    vo_io_cancel_wait_locked(wait, wait->id ? vo_io_find_locked(wait->id) : NULL);
    vo_unlock();
}

static void vo_io_collect(void) {
    vo_io_drain_releases();
    if (!vo_io_waits) return;
    vo_lock();
    uint64_t now = vo_millis();
    for (VoIoWait *wait = vo_io_waits, *next; wait; wait = next) {
        next = wait->next;
        if (wait->job != vo_isolate) continue;
        VoIoOperation **link = wait->id ? vo_io_find_locked(wait->id) : NULL;
        VoIoOperation *op = link ? *link : NULL;
        /* Publication wins over expiry. Only pending work can time out. */
        if (!wait->id || (vo_io_deliverable_locked(op) && op->phase == VO_IO_ARMED)) {
            if (wait->deadline > now) continue;
            wait->expired = 1;
            vo_io_cancel_wait_locked(wait, link);
        } else {
            vo_io_detach_locked(wait, op);
        }
        vo_task_queue(wait->task, 0);
    }
    vo_unlock();
}

#ifdef ASYNC_OPERATION_PROBE
static void vo_probe_before_park(uint64_t id);
#endif

/* The caller guards the ID through cancellation and final receive. Register
   under the publication lock so even a notification before park is retained. */
static int vo_io_wait_ready(uint64_t id, uint64_t deadline) {
    vo_task_prepare_wait();
    if (!id && deadline == UINT64_MAX) {
        fputs("VO4 invalid asynchronous wait\n", stderr);
        vo_cleanup_and_exit();
    }
    VoIoWait wait = {.task = vo_current, .job = vo_isolate, .id = id, .deadline = deadline};
    vo_lock();
    int registered = vo_io_register_locked(&wait);
    vo_unlock();
    if (!registered) return 1;
#ifdef ASYNC_OPERATION_PROBE
    vo_probe_before_park(id);
#endif
    vo_task_park();
    return !wait.expired;
}

static VoIoResult vo_io_await(uint64_t id, uint64_t deadline, void *out, size_t capacity, size_t *written) {
    return vo_io_wait_ready(id, deadline) ? vo_io_receive(id, out, capacity, written) : VO_IO_TIMEOUT;
}

/* The ID guard still owns an unread result if the destination expired. */
static VoIoResult vo_io_await_buffer(uint64_t id, uint64_t deadline,
                                     const VoIoDestination *dst, size_t *written) {
    if (!vo_io_wait_ready(id, deadline)) return VO_IO_TIMEOUT;
    unsigned char *bytes = vo_io_resolve(dst);
    return bytes ? vo_io_receive(id, bytes, dst->length, written) : VO_IO_GONE;
}

static int vo_io_active(VoIoOperation *op) {
    vo_lock();
    int active = op->phase != VO_IO_CANCELLED && !vo_closing;
    vo_unlock();
    return active;
}

#ifdef ASYNC_BACKEND_PROBE
static void vo_probe_before_work(VoIoOperation *job);
#endif

#ifdef _WIN32
static DWORD WINAPI vo_io_worker(void *unused) {
#else
static void *vo_io_worker(void *unused) {
#endif
    VoIoPool *pool = unused;
    vo_heap = &vo_io_heap;
    vo_lock();
    for (;;) {
        while (!pool->head && !vo_closing) vo_wait();
        if (!pool->head) break;
        VoIoOperation *job = pool->head;
        if (!vo_io_remove_locked(pool, job, 1)) abort();
        ++pool->busy;
        if (pool->head) {
            vo_io_arm_relief_locked(pool);
            if (pool->relief_at) vo_signal();
        }
        vo_unlock();
#ifdef ASYNC_BACKEND_PROBE
        vo_probe_before_work(job);
#endif
        /* Cancellation can win after dequeue. The worker still owes the
           terminal acknowledgement even when it skips the host call. */
        if (vo_io_active(job)) pool->run(job);
        else vo_io_complete(job->backend, job->id, 0, 1);
        vo_lock();
        --pool->busy;
        pool->relief_at = 0;
    }
    --pool->running;
    vo_signal();
    vo_unlock();
    return 0;
}

static unsigned long vo_io_start_worker_locked(VoIoPool *pool) {
    if (pool->started >= pool->limit || pool->started >= VO4_IO_WORKERS) return 0;
    VoThread *thread = &pool->threads[pool->started];
#ifdef _WIN32
    *thread = CreateThread(NULL, 0, vo_io_worker, pool, 0, NULL);
    if (!*thread) return GetLastError();
#else
    int error = pthread_create(thread, NULL, vo_io_worker, pool);
    if (error) return (unsigned long)error;
#endif
    ++pool->started;
    ++pool->running;
    return 0;
}

static void vo_io_join(VoIoPool *pool) {
    uint64_t deadline = vo_deadline_after(VO4_SHUTDOWN_WARNING_MS);
    int warned = 0;
    vo_lock();
    while (pool->running) {
        if (warned) { vo_wait(); continue; }
        if (vo_millis() < deadline) { vo_io_sleep_locked(deadline); continue; }
        warned = 1;
        vo_unlock();
        fputs("VO4 still waiting for blocking workers\n", stderr);
        vo_lock();
        vo_io_report_locked();
    }
    vo_unlock();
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

static VoIoRequest vo_io_request(VoIoOperation *op) {
    return (VoIoRequest){op->id, vo_io_bytes(op), op->capacity, op->input_size};
}

/* Providers that fail without setting a native code report zero. */
static void vo_io_clear_error(void) {
#ifdef _WIN32
    SetLastError(0);
#else
    errno = 0;
#endif
}

static unsigned long vo_io_native_error(void) {
#ifdef _WIN32
    return GetLastError();
#else
    return (unsigned long)errno;
#endif
}

/* A blocking adapter borrows the bytes only for the duration of work.
   The worker publishes after return, including on failure or cancellation. */
static void vo_io_run_work(VoIoOperation *op) {
    VoIoBackend *backend = op->backend;
    VoIoRequest request = vo_io_request(op);
    size_t written = 0;
    vo_io_clear_error();
    int failed = !backend->work(backend->context, request, &written);
    unsigned long code = failed ? vo_io_native_error() : 0;
    vo_io_publish(backend, request.id, written, failed, code);
}

static int vo_io_register(VoIoBackend *backend) {
    if (!vo_isolate || !backend || !backend->limit || backend->name || backend->header ||
        backend->prepaid || backend->local_ack || backend->await_disarm || backend->dispose) return 0;
    if (backend->mode == VO_IO_BLOCKING) {
        if (backend->submit || !backend->work || !backend->pool.threads ||
            backend->pool.reserve > 1 || backend->pool.limit <= backend->pool.reserve)
            return 0;
    } else if ((backend->mode != VO_IO_COMPLETION && backend->mode != VO_IO_READINESS) ||
               !backend->submit || backend->work || !backend->drain) return 0;
    vo_lock();
    if (vo_closing || vo_isolate_stopping() || vo_io_registered_locked(backend)) {
        vo_unlock();
        return 0;
    }
    /* Keep one scheduler worker available to monitor even a blocking
       drain hook. Shutdown must never need to allocate a new thread. */
    if (vo_io_last_backend == UINT64_MAX || (!vo_worker_count && !vo_choose_worker_locked())) {
        vo_unlock();
        return 0;
    }
    backend->number = ++vo_io_last_backend;
    if (backend->mode == VO_IO_BLOCKING) backend->pool.run = vo_io_run_work;
    vo_io_install(backend);
    vo_unlock();
    return 1;
}

/* A taken job can finish as soon as the queue lock is released. */
static VoIoResult vo_io_schedule(VoIoOperation *op, unsigned long *native_code) {
    VoIoBackend *backend = op->backend;
    VoIoResult status = VO_IO_ACCEPTED;
    vo_lock();
    if (vo_closing || vo_isolate_stopping()) status = VO_IO_STOPPED;
    else if (backend->mode == VO_IO_BLOCKING) {
        VoIoPool *pool = &backend->pool;
        if (pool->started < pool->limit - pool->reserve)
            *native_code = vo_io_start_worker_locked(pool);
        if (*native_code) status = VO_IO_FAILED;
        else vo_io_enqueue_locked(pool, op);
    }
    vo_unlock();
    return status;
}

/* Scoped blocking jobs hand off from ID cancellation to record disposal.
   The ID lives in this frame only while the wait can unwind through it.
   A non-null result leaves the caller's guard owning the claimed record. */
static VoIoResult vo_io_run_scoped(VoIoOperation **slot, VoOwner *guard,
                                   uint64_t deadline, VoNativeBuffer *errors) {
    VoIoOperation *op = *slot;
    VoIoBackend *backend = op->backend;
    uint64_t id = op->id;
    *slot = NULL;
    unsigned long error = 0;
    vo_track_value(guard, &id, vo_io_cancel, NULL);
    VoIoResult status = vo_io_schedule(op, &error);
    if (status != VO_IO_ACCEPTED) {
        vo_io_abandon(id);
    } else if (!vo_io_wait_ready(id, deadline)) {
        status = VO_IO_TIMEOUT;
    } else {
        status = vo_io_claim(id, backend, slot);
        if (status == VO_IO_GONE) vo_io_cancel(&id);
        else if (!*slot) abort();
    }
    vo_disarm_owner(guard);
    if (*slot) vo_track_value(guard, *slot, vo_io_free, NULL);
    else vo_co_checkpoint();
    /* Submission failure precedes any suspension or worker access. */
    if (status == VO_IO_FAILED && !*slot && error && errors) {
        memset(errors->bytes, 0, errors->length);
        for (unsigned i = 0; i < 4; ++i) errors->bytes[i] = (uint8_t)(error >> (8 * i));
    }
    return status;
}

/* Input is snapshotted before submission. The caller keeps the ID slot
   and guard in scope through receive. Rejection cannot retain access. */
static VoIoResult vo_io_submit_code(VoIoBackend *backend, const void *input, size_t bytes,
                                     size_t capacity, uint64_t *id, VoOwner *guard,
                                     unsigned long *native_code) {
    *native_code = 0;
    if (!id) return VO_IO_INVALID;
    *id = 0;
    if (!backend || (!backend->submit && !backend->work) || !guard || !vo_isolate ||
        !vo_current || bytes > capacity || (bytes && !input))
        return VO_IO_INVALID;
    vo_co_checkpoint();
    vo_require_outside_atomic();
    if (vo_current->co.outcome || vo_current->co.finally_depth) return VO_IO_STOPPED;
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(backend, capacity, NULL, &op);
    if (!op) return status;
    *id = op->id;
    vo_track_value(guard, id, vo_io_cancel, NULL);
    op->input_size = bytes;
    if (!vo_io_copy(vo_io_bytes(op), capacity, input, bytes)) abort();
    status = vo_io_schedule(op, native_code);
    /* No adapter calls under the scheduler lock. Completion can be inline. */
    if (status == VO_IO_ACCEPTED && backend->submit) {
        VoReleaseErrors saved = vo_release_save();
        vo_io_clear_error();
        if (!backend->submit(backend->context, vo_io_request(op))) {
            *native_code = vo_io_native_error();
            status = VO_IO_REJECTED;
        }
        vo_release_restore(saved);
    }
    if (status != VO_IO_ACCEPTED) {
        vo_io_abandon(*id);
        vo_disarm_owner(guard);
        *id = 0;
    }
    return status;
}

static VoIoResult vo_io_submit(VoIoBackend *backend, const void *input, size_t bytes,
                                size_t capacity, uint64_t *id, VoOwner *guard) {
    unsigned long ignored;
    return vo_io_submit_code(backend, input, bytes, capacity, id, guard, &ignored);
}

/* Scheduler turns have ended. Worker zero remains available for diagnostics
   while the entry thread runs stop and drain outside the scheduler lock. */
static void vo_io_monitor_locked(void) {
    uint64_t deadline = vo_deadline_after(VO4_SHUTDOWN_WARNING_MS);
    while (!vo_io_drained && vo_millis() < deadline) vo_io_sleep_locked(deadline);
    if (vo_io_drained) return;
    vo_unlock();
    fputs("VO4 still waiting for asynchronous backend shutdown\n", stderr);
    vo_lock();
    vo_io_report_locked();
}

static void vo_io_stop_backends(void) {
#ifdef VO4_SHUTDOWN_TRACE
    vo_io_progress(NULL, "admission stopped", 0);
#endif
    for (VoIoBackend *b = vo_io_backends; b; b = b->next)
        if (b->stop) {
            vo_io_progress(b, "stop", 0);
            b->stop(b->context);
        }
}

/* Drain covers callbacks already in flight, even after the last notice. */
static void vo_io_drain_backends(void) {
    while (vo_io_backends) {
        VoIoBackend *b = vo_io_backends;
        vo_io_progress(b, "join/drain", 0);
        if (b->mode == VO_IO_BLOCKING) vo_io_join(&b->pool);
        if (b->drain) b->drain(b->context);
        vo_io_progress(b, "acknowledgement", 0);
        vo_lock();
        while (b->pending) vo_wait();
        if (b->bytes) abort();
#ifdef VO4_SHUTDOWN_TRACE
        vo_unlock();
        vo_io_progress(b, "acknowledged", 0);
        vo_lock();
#endif
        vo_io_active_backend = NULL;
        vo_io_shutdown_stage = NULL;
        vo_unlock();
        vo_io_backends = b->next;
        b->next = NULL;
    }
}

#endif
