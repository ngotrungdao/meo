/* Compile against tcp_async emitted as program.c. The generated entry never runs. */
#define main unused_tcp_entry
#include "program.c"
#undef main
#include <assert.h>

static int leases, releases;
static int fake_arm(Vo4ReadyInterest *interest) {
    assert(vo4_ready_reserve(interest->id, 17));
    interest->registered = 1;
    ++leases;
    return 0;
}
static void fake_disarm(Vo4ReadyInterest *interest) {
    assert(leases == 1 && vo_ready_deferred == 1);
    vo_lock();
    vo_closing = 1;
    vo_unlock();
    assert(vo_io_complete(&vo_ready_backend, interest->id, 0, 0) == VO_IO_DISCARDED);
    assert(vo_io_pending && vo_io_requests == 1 && vo_io_buffer_bytes >= 17);
    assert(vo_ready_backend.pending == 1 && vo_ready_backend.bytes >= 17);
    --leases;
}
static Vo4ReadyResult fake_release(uintptr_t handle) {
    assert(handle == 7 && !leases && !vo_io_pending && !vo_io_requests && !vo_io_buffer_bytes);
    assert(!vo_ready_backend.pending && !vo_ready_backend.bytes && !releases);
    ++releases;
    return vo_ready_error("close", 73);
}
int main(void) {
#if !defined(_WIN32) && !defined(__APPLE__)
    vo_init_condition();
#endif
    static VoIsolate owner;
    vo_isolate = &owner;
    vo_current = &owner.root;
    vo_io_install(&vo_ready_backend);
    const Vo4ReadyProvider provider = {
        .invalid = UINTPTR_MAX, .release = fake_release, .arm = fake_arm,
        .disarm = fake_disarm, .close_error = "expected fake release (code "
    };
    VoReady socket = {.provider=&provider, .handle=7, .isolate=&owner};
    VoOwner guard;
    VoReadyWatch watch;
    assert(!vo_ready_watch(&watch, &guard, &socket, VO_TCP_READ));
    uint64_t id = watch.interest.id;
    VoIoWait wait = {.job=&owner, .task=vo_current, .id=id, .previous=&vo_io_waits};
    vo_io_waits = vo_current->io_wait = &wait;
    vo_lock();
    vo_io_cancel_wait_locked(&wait, vo_io_find_locked(id));
    vo_unlock();
    assert(!vo_io_waits && !vo_current->io_wait);
    assert(!vo_ready_close(&socket).operation && !vo_ready_close(&socket).operation);
    assert(vo_io_pending && vo_ready_deferred == 1);
    vo_release_owner();
    assert(!vo_ready_deferred && releases == 1 && !leases);
    assert(vo_io_complete(&vo_ready_backend, id, 0, 0) == VO_IO_STALE);
    vo_lock();
    vo_io_detach_budget_locked(&owner);
    vo_unlock();
    vo_io_stop_backends();
    vo_io_drain_backends();
    assert(!vo_io_heap.bytes && !vo_main_heap.bytes && !vo_process_heap.bytes);
    assert(!vo_io_backends && !vo_io_waits && !vo_io_pending);
#if !defined(_WIN32) && !defined(__APPLE__)
    assert(!pthread_cond_destroy(&vo_pool_condition));
#endif
    puts("PASS readiness withdrawal");
    return 0;
}
