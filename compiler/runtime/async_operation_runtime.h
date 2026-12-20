#ifndef VO4_ASYNC_OPERATION_RUNTIME_H
#define VO4_ASYNC_OPERATION_RUNTIME_H

/* Internal lifecycle pilot. Include after the isolate runtime. */
#include <string.h>

typedef enum { VO_IO_PENDING, VO_IO_ARMED, VO_IO_READY, VO_IO_CANCELLED } VoIoPhase;
typedef enum { VO_IO_STALE, VO_IO_EARLY, VO_IO_NOTIFY, VO_IO_DISCARDED } VoIoNotice;
typedef enum { VO_IO_WAIT, VO_IO_COMMITTED, VO_IO_FAILED, VO_IO_GONE } VoIoResult;

typedef struct VoIoOperation {
    struct VoIoOperation *next;
    uint64_t id;
    VoIoPhase phase;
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
    vo_unlock();
    return notice;
}

/* A task guard relinquishes delivery, never the backend's buffer lease. */
static void vo_io_cancel(void *slot) {
    uint64_t id = *(uint64_t *)slot;
    vo_lock();
    VoIoOperation **link = vo_io_find_locked(id);
    VoIoOperation *op = *link;
    if (op && op->phase == VO_IO_READY) {
        *link = op->next;
        vo_unlock();
        vo_heap_free(op);
        return;
    }
    if (op)
        op->phase = VO_IO_CANCELLED;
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

#endif
