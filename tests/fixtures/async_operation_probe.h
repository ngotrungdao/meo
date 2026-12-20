#include "async_operation_runtime.h"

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
    if (vo_io_pending || vo_io_heap.bytes)
        abort();
}

void vo_probe_io_cases(void) {
    unsigned char *buffer;
    unsigned char out[4] = {0};
    size_t written = 99;
    uint64_t first = io_start(&buffer);
    memcpy(buffer, "test", 4);
    if (vo_io_finish(first, 4, 0) != VO_IO_EARLY ||
        vo_io_finish(first, 0, 1) != VO_IO_STALE ||
        vo_io_receive(first, out, sizeof(out), &written) != VO_IO_COMMITTED ||
        written != 4 || memcmp(out, "test", 4))
        abort();
    vo_io_cancel(&first);
    io_check_empty();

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
            vo_io_receive(id, out, i == 2 ? 3 : 4, &written) != VO_IO_FAILED ||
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
    for (int i = 0; i < 32; ++i) {
        unsigned char *buffer, out = 0;
        size_t written = 0;
        uint64_t id = io_start(&buffer);
        if (vo_io_receive(id, &out, 1, &written) != VO_IO_WAIT)
            abort();
        io_submit(id, buffer, 0);
        if (i % 2)
            vo_io_cancel(&id);
        vo_lock();
        while (io_request)
            vo_wait();
        vo_unlock();
        VoIoResult result = vo_io_receive(id, &out, 1, &written);
        if (i % 2 ? (result != VO_IO_GONE || out || written) :
                    (result != VO_IO_COMMITTED || out != 7 || written != 1))
            abort();
        io_check_empty();
    }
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
    uint64_t id = io_start(&buffer);
    VoOwner guard;
    vo_track_value(&guard, &id, io_detach, NULL);
    if (vo_io_receive(id, &out, 1, &written) != VO_IO_WAIT)
        abort();
    io_submit(id, buffer, 1);
    vo_task_pause(1);
    abort();
}
