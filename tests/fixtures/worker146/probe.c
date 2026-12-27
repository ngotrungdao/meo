/* Use the emitted runtime, never the network entry. One worker and a condition
   barrier place cancellation on each side of entry and publication. */
#define main unused_network_entry
#include "program.c"
#undef main
#include <assert.h>

static MeoIsolate owner;
typedef struct { int accessed, released; } Token;
static Token tokens[4];
static uint64_t entered, cancellation;
static int resume_work, completed;

static void release_token(void *handle) {
    Token *token = handle;
    assert(meo_isolate == &owner && !token->released);
    ++token->released;
}

static int work(void *context, MeoIoRequest request, size_t *written) {
    (void)context;
    assert(request.input_size == 1 && request.capacity == 1);
    unsigned index = request.data[0];
    assert(index < 4 && index != 1); /* The queued request must never enter. */
    meo_lock();
    if (!index) {
        entered = request.id;
        meo_signal();
        while (!resume_work) meo_wait();
        assert(cancellation == request.id);
    }
    assert(!tokens[index].released);
    ++tokens[index].accessed;
    request.data[0] = 77;
    *written = 1;
    meo_unlock();
    return 1;
}

static void cancel_work(void *context, uint64_t id) {
    (void)context;
    assert(id == entered && !cancellation);
    cancellation = id;
}

/* Wait for publication itself, not merely for the adapter to return. */
static void run_checked(MeoIoOperation *op) {
    meo_io_run_work(op);
    meo_lock();
    ++completed;
    meo_signal();
    meo_unlock();
}
static void wait_completed(int target) {
    meo_lock();
    while (completed < target) meo_wait();
    meo_unlock();
}

static MeoThread threads[1];
static MeoIoBackend blocking = {
    .name = "offline", .mode = MEO_IO_BLOCKING, .limit = 2,
    .pool = {.threads = threads, .limit = 1, .run = run_checked},
    .work = work, .cancel = cancel_work
};

static uint64_t submit(MeoNativeResource *resource, unsigned index) {
    resource->release = release_token;
    meo_native_resource_acquire(resource, &tokens[index]);
    MeoIoOperation *op;
    void *handle;
    assert(meo_io_bind_resource(&blocking, resource, 1, &op, &handle) == MEO_IO_ACCEPTED);
    assert(handle == &tokens[index]);
    uint64_t id = op->id;
    meo_io_bytes(op)[0] = (unsigned char)index;
    op->input_size = 1;
    unsigned long code = 0;
    assert(meo_io_schedule(op, &code) == MEO_IO_ACCEPTED);
    return id;
}

static void no_delivery(uint64_t id) {
    unsigned char destination = 0xab;
    size_t written = 9;
    assert(meo_io_receive(id, &destination, 1, &written) == MEO_IO_GONE);
    assert(destination == 0xab && written == 9);
}

static void check_worker(void) {
    MeoNativeResource resources[4] = {0};
    uint64_t active = submit(&resources[0], 0);
    meo_lock();
    while (!entered) meo_wait();
    meo_unlock();
    assert(entered == active);
    uint64_t queued = submit(&resources[1], 1);
    meo_io_cancel(&queued);
    meo_native_resource_close(&resources[1]);
    assert(!cancellation && !tokens[1].accessed && tokens[1].released == 1);
    assert(meo_io_complete(&blocking, queued, 1, 0) == MEO_IO_STALE);
    no_delivery(queued);

    meo_io_cancel(&active);
    meo_io_cancel(&active);
    meo_native_resource_close(&resources[0]);
    meo_native_resource_close(&resources[0]);
    meo_io_drain_releases();
    assert(cancellation == active && owner.retiring == 1 && !tokens[0].released);
    assert(blocking.pending == 1 && blocking.bytes == 1);
    assert(meo_io_requests == 1 && meo_io_buffer_bytes == 1);
    no_delivery(active);
    meo_lock();
    resume_work = 1;
    meo_signal();
    meo_unlock();
    wait_completed(1);
    assert(tokens[0].accessed == 1 && !tokens[0].released);
    meo_io_drain_releases();
    assert(!owner.retiring && tokens[0].released == 1);
    assert(meo_io_complete(&blocking, active, 1, 0) == MEO_IO_STALE);
    no_delivery(active);

    uint64_t ready = submit(&resources[2], 2);
    wait_completed(2);
    meo_io_cancel(&ready);
    meo_native_resource_close(&resources[2]);
    assert(tokens[2].accessed == 1 && tokens[2].released == 1);
    assert(meo_io_complete(&blocking, ready, 1, 0) == MEO_IO_STALE);
    no_delivery(ready);

    uint64_t control = submit(&resources[3], 3);
    wait_completed(3);
    size_t written = 0;
    unsigned char destination = 0;
    assert(meo_io_receive(control, &destination, 1, &written) == MEO_IO_COMMITTED);
    assert(destination == 77 && written == 1);
    no_delivery(control);
    meo_native_resource_close(&resources[3]);
    assert(tokens[3].accessed == 1 && tokens[3].released == 1);
    assert(!blocking.pending && !blocking.bytes);
}

enum Stage { REJECT_ARM, WATCHING, NOTIFIED };
static enum Stage stage;
static int watches, releases;
static int arm(MeoReadyInterest *interest) {
    assert(meo_ready_reserve(interest->id, 17));
    if (stage == REJECT_ARM) return 73;
    interest->registered = 1;
    ++watches;
    return 0;
}
static void disarm(MeoReadyInterest *interest) {
    assert(watches == 1 && meo_ready_deferred == 1 && !releases);
    assert(meo_io_complete(&meo_ready_backend, interest->id, 0, 0) == MEO_IO_DISCARDED);
    assert(meo_ready_backend.pending == 1 && meo_ready_backend.bytes >= 17);
    assert(meo_io_requests == 1 && meo_io_buffer_bytes >= 17);
    --watches;
}
static MeoReadyResult release_watch(uintptr_t handle) {
    assert(handle == 7 && !watches && !releases);
    assert(!meo_io_pending && !meo_io_requests && !meo_io_buffer_bytes);
    assert(!meo_ready_backend.pending && !meo_ready_backend.bytes);
    ++releases;
    return (MeoReadyResult){0};
}

static void check_watch(enum Stage when) {
    const MeoReadyProvider provider = {
        .invalid = UINTPTR_MAX, .release = release_watch, .arm = arm, .disarm = disarm
    };
    MeoReady source = {.provider = &provider, .handle = 7, .isolate = &owner};
    MeoOwner guard;
    MeoReadyWatch watch;
    stage = when;
    releases = 0;
    int result = meo_ready_watch(&watch, &guard, &source, MEO_TCP_READ);
    assert(result == (when == REJECT_ARM ? 73 : 0));
    uint64_t id = watch.interest.id;
    if (when != REJECT_ARM) {
        if (when == NOTIFIED)
            assert(meo_io_complete(&meo_ready_backend, id, 0, 0) == MEO_IO_EARLY);
        MeoIoWait wait = {.job = &owner, .task = meo_current, .id = id,
                          .previous = &meo_io_waits};
        meo_io_waits = meo_current->io_wait = &wait;
        meo_lock();
        meo_io_cancel_wait_locked(&wait, meo_io_find_locked(id));
        meo_unlock();
        assert(!meo_io_waits && !meo_current->io_wait);
        no_delivery(id);
    }
    assert(!meo_ready_close(&source).operation && !meo_ready_close(&source).operation);
    if (when != REJECT_ARM) {
        assert(!releases && watches == 1 && meo_ready_deferred == 1);
        meo_release_owner();
    }
    assert(!meo_ready_deferred && !watches && releases == 1);
    assert(meo_io_complete(&meo_ready_backend, id, 0, 0) == MEO_IO_STALE);
    no_delivery(id);
}

int main(void) {
#if !defined(_WIN32) && !defined(__APPLE__)
    meo_init_condition();
#endif
    meo_isolate = &owner;
    meo_current = &owner.root;
    meo_io_install(&meo_ready_backend);
    meo_io_install(&blocking);
    check_worker();
    check_watch(REJECT_ARM);
    check_watch(WATCHING);
    check_watch(NOTIFIED);
    meo_lock();
    meo_io_detach_budget_locked(&owner);
    meo_closing = 1;
    meo_signal();
    meo_unlock();
    meo_io_stop_backends();
    meo_io_drain_backends();
    assert(!meo_io_backends && !meo_io_waits && !meo_io_pending);
    assert(!owner.retiring && !owner.releases && !blocking.pool.running);
    assert(!meo_io_heap.bytes && !meo_main_heap.bytes && !meo_process_heap.bytes);
#if !defined(_WIN32) && !defined(__APPLE__)
    assert(!pthread_cond_destroy(&meo_pool_condition));
#endif
    puts("PASS offline worker and readiness");
    return 0;
}
