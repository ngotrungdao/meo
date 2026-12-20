#ifndef VO4_ASYNC_OPERATION_RUNTIME_H
#define VO4_ASYNC_OPERATION_RUNTIME_H

/* Internal scheduler pilot. Only the owning worker touches a parked task. */
#include <string.h>

typedef enum { VO_IO_PENDING, VO_IO_ARMED, VO_IO_READY, VO_IO_CANCELLED } VoIoPhase;
typedef enum { VO_IO_STALE, VO_IO_EARLY, VO_IO_NOTIFY, VO_IO_DISCARDED } VoIoNotice;
typedef enum { VO_IO_WAIT, VO_IO_COMMITTED, VO_IO_FAILED, VO_IO_GONE, VO_IO_TIMEOUT } VoIoResult;

typedef struct VoIoOperation {
    struct VoIoOperation *next;
    uint64_t id;
    VoIoPhase phase;
    VoIsolate *notify;
    size_t capacity, transferred;
    int failed;
    unsigned char buffer[];
} VoIoOperation;

static VoHeap vo_io_heap;
static VoIoOperation *vo_io_pending;
static uint64_t vo_io_last_id;

static VoIoOperation **vo_io_find_locked(uint64_t id) {
    VoIoOperation **link = &vo_io_pending;
    while (*link && (*link)->id != id)
        link = &(*link)->next;
    return link;
}

/* The backend may use the buffer until its first terminal notification.
   Only the non-reused ID may appear in subsequent notifications. */
static uint64_t vo_io_begin(size_t capacity, unsigned char **buffer) {
    *buffer = NULL;
    if (capacity > SIZE_MAX - sizeof(VoIoOperation))
        return 0;
    VoHeap *saved = vo_heap;
    vo_heap = &vo_io_heap;
    VoIoOperation *op = vo_heap_allocate(sizeof(*op) + capacity, 1);
    vo_heap = saved;
    if (!op)
        return 0;
    op->capacity = capacity;
    vo_lock();
    if (vo_isolate_stopping() || vo_io_last_id == UINT64_MAX) {
        vo_unlock();
        vo_heap_free(op);
        return 0;
    }
    op->id = ++vo_io_last_id;
    op->next = vo_io_pending;
    vo_io_pending = op;
    vo_unlock();
    *buffer = op->buffer;
    return op->id;
}

static VoIoNotice vo_io_finish(uint64_t id, size_t transferred, int failed) {
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (!op || op->phase == VO_IO_READY) {
        vo_unlock();
        return VO_IO_STALE;
    }
    if (op->phase == VO_IO_CANCELLED) {
        *link = op->next;
        vo_unlock();
        vo_heap_free(op);
        return VO_IO_DISCARDED;
    }
    VoIoNotice notice = op->phase == VO_IO_ARMED ? VO_IO_NOTIFY : VO_IO_EARLY;
    op->failed = failed || transferred > op->capacity;
    op->transferred = transferred;
    op->phase = VO_IO_READY;
    if (op->notify)
        vo_notify_locked(op->notify);
    vo_unlock();
    return notice;
}

/* A task guard relinquishes delivery, never the backend's buffer lease. */
static void vo_io_cancel(void *slot) {
    uint64_t id = *(uint64_t *)slot;
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (op && op->notify)
        vo_notify_locked(op->notify);
    if (op && op->phase == VO_IO_READY) {
        *link = op->next;
        vo_unlock();
        vo_heap_free(op);
        return;
    }
    if (op) {
        op->notify = NULL;
        op->phase = VO_IO_CANCELLED;
    }
    vo_unlock();
}

/* Owner only. Arming and checking readiness are one locked decision.
   A successful unlink commits delivery; no suspension until the copy ends. */
static VoIoResult vo_io_receive(uint64_t id, void *destination, size_t capacity, size_t *written) {
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (!op || op->phase == VO_IO_CANCELLED || vo_isolate_stopping() || vo_current->co.cancel_requested) {
        vo_unlock();
        return VO_IO_GONE;
    }
    if (op->phase != VO_IO_READY) {
        op->phase = VO_IO_ARMED;
        vo_unlock();
        return VO_IO_WAIT;
    }
    *link = op->next;
    vo_unlock();
    int failed = op->failed || op->transferred > capacity || (op->transferred && !destination);
    if (!failed) {
        if (op->transferred)
            memcpy(destination, op->buffer, op->transferred);
        *written = op->transferred;
    }
    vo_heap_free(op);
    return failed ? VO_IO_FAILED : VO_IO_COMMITTED;
}

typedef struct VoIoWait {
    struct VoIoWait *next;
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

static uint64_t vo_io_deadline_locked(void) {
    if (!vo_io_waits || vo_io_waits->deadline == UINT64_MAX)
        return UINT64_MAX;
    if (vo_io_waits->deadline <= vo_millis())
        vo_notify_locked(vo_io_waits->job);
    return vo_io_waits->deadline;
}

static void vo_io_sleep_locked(uint64_t deadline) {
    if (deadline == UINT64_MAX) {
        vo_wait();
        return;
    }
    uint64_t now = vo_millis();
    if (deadline > now) {
        uint64_t delay = deadline - now;
#ifdef ASYNC_OPERATION_PROBE
        ++vo_io_timed_sleeps;
#endif
        vo_wait_ms(delay > INT32_MAX ? INT32_MAX : (unsigned)delay);
    }
}

static void vo_io_detach_locked(VoIoWait **link, VoIoOperation *op) {
    VoIoWait *wait = *link;
    *link = wait->next;
    wait->task->io_wait = NULL;
    if (op)
        op->notify = NULL;
}

static void vo_io_unwait(VoTask *task) {
    VoIoWait **link = &vo_io_waits;
    while (*link != task->io_wait)
        link = &(*link)->next;
    vo_lock();
    vo_io_detach_locked(link, *vo_io_find_locked(task->io_wait->id));
    vo_unlock();
}

static void vo_io_collect(void) {
    if (!vo_io_waits)
        return;
    vo_lock();
    uint64_t now = vo_millis();
    VoIoWait **link = &vo_io_waits;
    while (*link) {
        VoIoWait *wait = *link;
        if (wait->job != vo_isolate) {
            link = &wait->next;
            continue;
        }
        VoIoOperation *op = wait->id ? *vo_io_find_locked(wait->id) : NULL;
        if (!wait->id || (op && op->phase == VO_IO_ARMED)) {
            if (wait->deadline > now) {
                link = &wait->next;
                continue;
            }
            wait->expired = 1;
            if (op)
                op->phase = VO_IO_CANCELLED;
        }
        vo_io_detach_locked(link, op);
        vo_task_queue(wait->task, 0);
    }
    vo_unlock();
}

/* The caller guards the ID through cancellation and the final receive.
   Recheck under the publication lock so a completion between arm and park
   either prevents parking or queues this isolate, never neither. */
static VoIoResult vo_io_await(uint64_t id, uint64_t deadline, void *out, size_t capacity, size_t *written) {
    vo_co_checkpoint();
    if (vo_current->co.outcome || vo_current->co.finally_depth || (!id && deadline == UINT64_MAX)) {
        fputs("VO4 invalid asynchronous wait\n", stderr);
        vo_cleanup_and_exit();
    }
    VoIoWait wait = {.task = vo_current, .job = vo_isolate, .id = id, .deadline = deadline};
    vo_lock();
    if (id) {
        VoIoOperation *op = *vo_io_find_locked(id);
        if (!op || op->phase == VO_IO_READY || op->phase == VO_IO_CANCELLED) {
            vo_unlock();
            return vo_io_receive(id, out, capacity, written);
        }
        if (op->notify)
            abort();
        op->phase = VO_IO_ARMED;
        op->notify = vo_isolate;
    }
    VoIoWait **link = &vo_io_waits;
    while (*link && (*link)->deadline <= deadline)
        link = &(*link)->next;
    wait.next = *link;
    *link = &wait;
    vo_current->io_wait = &wait;
    vo_unlock();
    vo_task_pause(1);
    return wait.expired ? VO_IO_TIMEOUT : vo_io_receive(id, out, capacity, written);
}

#endif
