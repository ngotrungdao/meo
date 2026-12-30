/* Compile against tcp_async emitted as program.c. The generated entry never runs. */
#define main unused_tcp_entry
#include "program.c"
#undef main
#include <assert.h>

static int leases, releases;
static int fake_arm(MeoReadyInterest *interest) {
    assert(meo_ready_reserve(interest->id, 17));
    interest->registered = 1;
    ++leases;
    return 0;
}
static void fake_disarm(MeoReadyInterest *interest) {
    assert(leases == 1 && meo_ready_deferred == 1);
    meo_lock();
    meo_closing = 1;
    meo_unlock();
    assert(meo_io_complete(&meo_ready_backend, interest->id, 0, 0) == MEO_IO_DISCARDED);
    assert(meo_io_pending && meo_io_requests == 1 && meo_io_buffer_bytes >= 17);
    assert(meo_ready_backend.pending == 1 && meo_ready_backend.bytes >= 17);
    --leases;
}
static MeoReadyResult fake_release(uintptr_t handle) {
    assert(handle == 7 && !leases && !meo_io_pending && !meo_io_requests && !meo_io_buffer_bytes);
    assert(!meo_ready_backend.pending && !meo_ready_backend.bytes && !releases);
    ++releases;
    return meo_ready_error("close", 73);
}
int main(void) {
#if !defined(_WIN32) && !defined(__APPLE__)
    meo_init_condition();
#endif
    static MeoIsolate owner;
    meo_isolate = &owner;
    meo_current = &owner.root;
    meo_io_install(&meo_ready_backend);
    const MeoReadyProvider provider = {
        .invalid = UINTPTR_MAX, .release = fake_release, .arm = fake_arm,
        .disarm = fake_disarm, .close_error = "expected fake release (code "
    };
    MeoReady socket = {.provider=&provider, .handle=7, .isolate=&owner};
    MeoOwner guard;
    MeoReadyWatch watch;
    assert(!meo_ready_watch(&watch, &guard, &socket, MEO_TCP_READ));
    uint64_t id = watch.interest.id;
    MeoIoWait wait = {.job=&owner, .task=meo_current, .id=id, .previous=&meo_io_waits};
    meo_io_waits = meo_current->io_wait = &wait;
    meo_lock();
    meo_io_cancel_wait_locked(&wait, meo_io_find_locked(id));
    meo_unlock();
    assert(!meo_io_waits && !meo_current->io_wait);
    assert(!meo_ready_close(&socket).operation && !meo_ready_close(&socket).operation);
    assert(meo_io_pending && meo_ready_deferred == 1);
    meo_release_owner();
    assert(!meo_ready_deferred && releases == 1 && !leases);
    assert(meo_io_complete(&meo_ready_backend, id, 0, 0) == MEO_IO_STALE);
    meo_lock();
    meo_io_detach_budget_locked(&owner);
    meo_unlock();
    meo_io_stop_backends();
    meo_io_drain_backends();
    assert(!meo_io_heap.bytes && !meo_main_heap.bytes && !meo_process_heap.bytes);
    assert(!meo_io_backends && !meo_io_waits && !meo_io_pending);
#if !defined(_WIN32) && !defined(__APPLE__)
    assert(!pthread_cond_destroy(&meo_pool_condition));
#endif
    puts("PASS readiness withdrawal");
    return 0;
}
