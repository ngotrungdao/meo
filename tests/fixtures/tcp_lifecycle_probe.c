/* check_tcp_lifecycle.py inserts the production functions at the markers. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
/* @api */
#ifndef _WIN32
#define _WIN32 1
#endif
#define MEO_READINESS
#define MEO_RUNTIME_VALIDATE
#define MEO_SHUTDOWN_TRACE
typedef int MeoTcpFd;
/* @ledger */
typedef unsigned long u_long, DWORD;
typedef void *HANDLE, *WSAEVENT;
#define WINAPI
#define MEO_TCP_INVALID (-1)
#define MEO_TCP_ERROR() 73
#define WSAGetLastError() 73
#define GetLastError() 73
#define WSA_MAXIMUM_WAIT_EVENTS 2
#define WSA_WAIT_FAILED 999
#define WSA_WAIT_EVENT_0 0
#define WSA_WAIT_TIMEOUT 258
#define WAIT_OBJECT_0 0
#define WSAENOBUFS 55
#define WSAECONNRESET 54
#define FD_CONNECT 1
#define FD_CONNECT_BIT 0
#define FD_CLOSE 2
#define FD_ACCEPT 4
#define FD_READ 8
#define FD_WRITE 16
static int locked, handles, fail_event, fail_thread, fail_select, fail_close;
static int reset, wait_index, notified, joined, reports, event_mask, event_error;
static void meo_lock(void) { assert(!locked); locked = 1; }
static void meo_unlock(void) { assert(locked); locked = 0; }
#define meo_ready_lock meo_lock
#define meo_ready_unlock meo_unlock
static void meo_ready_report(const char *s, int code) { ++reports; }
static void meo_ready_notify(uint64_t id) { assert(!locked); notified = id; }
static void *new_event(void) {
    if (handles == fail_event) return NULL;
    return (void *)(uintptr_t)++handles;
}
#define WSACreateEvent new_event
#define WSACloseEvent(e) (handles-- > 0)
#define CreateThread(a,b,c,d,e,f) (fail_thread ? NULL : new_event())
#define CloseHandle(e) (handles-- > 0)
#define WSAEventSelect(fd,e,m) (fail_select)
#define WSAResetEvent(e) (++reset)
#define WSASetEvent(e) (1)
#define WaitForSingleObject(t,d) (assert(!locked), ++joined, 0)
#define WSAWaitForMultipleEvents(n,e,a,b,c) fake_wait(n)
static DWORD fake_wait(int n) {
    static const DWORD sequence[] = {1, WSA_WAIT_TIMEOUT, 1, 0, 0};
    assert(wait_index < 5 && locked == (n == 1));
    return sequence[wait_index++];
}
typedef struct { long lNetworkEvents; int *iErrorCode; } WSANETWORKEVENTS;
static int enumerate(WSANETWORKEVENTS *e) {
    if (event_mask < 0) return 1;
    e->lNetworkEvents = event_mask;
    e->iErrorCode = event_mask & FD_CONNECT ? &event_error : NULL;
    return 0;
}
#define WSAEnumNetworkEvents(fd,h,e) enumerate(e)
#define SetHandleInformation(a,b,c) (!fail_select)
#define ioctlsocket(a,b,c) 0
#define closesocket(fd) fail_close
#define meo_tcp_start() 0
#define meo_tcp_shutdown() 0
#include "common.h"
#include "lifetime.h"
/* @setup */
/* @finish */
#include "windows/reactor.h"
#include "reactor.h"

typedef int MeoObject, MeoIsolate, MeoReleaseErrors, MeoIoNotice;
typedef struct Wait {
    struct Wait *next;
    MeoIsolate *job;
    uint64_t id, deadline;
    int expired;
} MeoIoWait;
static MeoIoWait *meo_io_waits;
static int deliveries;
#define meo_io_drain_releases() ((void)0)
#define meo_task_queue(t,n) (++deliveries)
static MeoIsolate isolate, *meo_isolate = &isolate;
typedef struct {
    size_t bytes, pending;
    uint64_t number;
    const char *name;
    int mode, await_disarm, local_ack;
} MeoIoBackend;
static MeoIoBackend meo_ready_backend = {.await_disarm=1, .local_ack=1};
enum { MEO_IO_READY, MEO_IO_CANCELLED, MEO_IO_ARMED, MEO_IO_NOTIFY, MEO_IO_EARLY,
       MEO_IO_FAILED, MEO_IO_INVALID, MEO_IO_COMMITTED, MEO_IO_STALE, MEO_IO_DISCARDED,
       MEO_IO_BLOCKING, MEO_IO_READINESS };
typedef struct Op {
    struct Op *next;
    MeoIoBackend *backend;
    MeoIsolate *owner;
    struct { int retired; } *lifetime;
    uint64_t id, started_ms;
    int phase, result, notify, native_code;
    size_t capacity, transferred;
} MeoIoOperation;
static MeoIoOperation *meo_io_pending;
static size_t meo_io_requests, meo_io_buffer_bytes;
static int meo_closing, meo_worker_count, meo_workers = 1, start_worker;
static int meo_choose_worker_locked(void) {
    assert(locked && !meo_closing);
    return meo_worker_count = start_worker;
}
#define meo_io_free(op) abort()
#define meo_notify_locked(job) abort()
#define meo_io_detach_locked(w,o) (meo_io_waits = NULL)
#define meo_io_withdraw_locked(link,q) abort()
#define MEO_SHUTDOWN_WARNING_MS 20
static uint64_t clock_ms;
#define meo_millis() clock_ms
#define meo_deadline_after(t) (clock_ms + (t))
#define meo_io_sleep_locked(t) (clock_ms = (t))
/* @operations */
static size_t meo_ready_deferred;
static void meo_io_abandon(uint64_t id) {
    assert(!meo_tcp_watches && meo_io_pending && meo_io_pending->id == id);
    meo_io_pending = NULL;
}
#define meo_release_save() 0
#define meo_release_restore(s) ((void)0)
#define meo_release_code meo_ready_report
/* @owner */
typedef int MeoOwner;
static MeoIoOperation admission;
static int deny;
static MeoReadyWatch *tracked;
static uint64_t meo_io_start(MeoIoBackend *backend, size_t capacity, unsigned char **buffer) {
    assert(!meo_io_pending);
    if (deny) return 0;
    admission = (MeoIoOperation){.backend=backend,.owner=meo_isolate,.id=41,.phase=MEO_IO_ARMED};
    meo_io_pending = &admission;
    return admission.id;
}
static void unwind(void) {
    assert(tracked);
    meo_ready_unwatch(tracked);
    tracked = NULL;
}
#define meo_release_owner unwind
#define meo_track_value(g,w,f,n) (tracked = (w))
/* @watch */
#undef meo_release_owner
static int partial_arm(MeoReadyInterest *interest) {
    assert(meo_tcp_register(interest) == 0);
    return 73;
}
typedef struct { unsigned char *bytes; size_t length; uint64_t view_epoch; } MeoNativeBuffer;
typedef struct {
    size_t length, offset;
    uint64_t epoch;
    MeoIsolate *owner;
    MeoNativeBuffer *identity;
} MeoIoDestination;
static unsigned char storage[3];
static int expired, calls, guards;
#define meo_co_checkpoint() ((void)0)
#define meo_ready_deadline(t) 100
#define meo_io_capture(dst,w,b,o,l) (*(dst)=(MeoIoDestination){l,o,(b)->view_epoch,meo_isolate,b}, ++guards, 1)
#define meo_weak_target(id) (expired ? NULL : (id))
#define meo_io_wait_ready(id,t) (abort(), 0)
#define meo_release_owner() (--guards)
/* @transfer */
static MeoReadyResult write_step(MeoReadyCall *call) {
    assert(call->input == storage + (calls ? calls - 1 : 0) && call->size == 3 - calls);
    ++calls;
    if (calls == 1) expired = 1;
    return (MeoReadyResult){.value=1, .again=1};
}
int main(void) {
    assert(!meo_ready_monitor() && !meo_io_monitor_required);
    start_worker = 1;
    assert(meo_ready_monitor() && meo_io_monitor_required);
    meo_closing = 1;
    assert(!meo_ready_monitor());
    meo_closing = 0;
    assert(probe_acquire(7) && probe_acquire(8) && !probe_acquire(7));
    assert(probe_retire(7) && !probe_retire(7) && live_generation[1]);
    assert(probe_acquire(7) && probe_retire(7) && probe_retire(8));
    assert(acquired == attempted && !live_generation[2]);
    int fd = 7;
    MeoReadyProvider p = {.invalid=UINTPTR_MAX, .release=meoNetRelease,
                          .disarm=meo_tcp_unregister, .argument=22};
    MeoReady owner = {.provider=&p, .isolate=meo_isolate, .handle=fd};
    fail_select = 1;
    assert(meo_tcp_setup(&fd).code == 73 && meo_tcp_live == 1);
    assert(!meo_ready_close(&owner).operation && !meo_ready_close(&owner).operation);
    assert(meo_tcp_attempts == 1 && meo_tcp_closed == 1);
    event_error = 99;
    event_mask = -1; assert(meo_tcp_finish(fd).code == 73);
    event_mask = 0; assert(meo_tcp_finish(fd).code == WSAECONNRESET);
    event_mask = FD_CLOSE; assert(meo_tcp_finish(fd).code == WSAECONNRESET);
    event_mask = FD_CONNECT; assert(meo_tcp_finish(fd).code == 99);
    event_mask |= FD_CLOSE; assert(meo_tcp_finish(fd).code == 99);
    event_error = 0; assert(!meo_tcp_finish(fd).operation);
    event_mask = FD_CONNECT; assert(!meo_tcp_finish(fd).operation);

    MeoReadyWatch watch = {{42,fd,MEO_TCP_CONNECT,0},&p,&owner};
    fail_event = 1;
    assert(meo_tcp_register(&watch.interest) == 73 && !handles);
    fail_event = -1; fail_thread = 1;
    assert(meo_tcp_register(&watch.interest) == 73 && !handles);
    fail_thread = 0;
    assert(meo_tcp_register(&watch.interest) == 73 && !watch.interest.registered);
    fail_select = 0;
    assert(!meo_tcp_setup(&fd).operation);
    owner.handle = fd;
    MeoReadyWatch rejected;
    MeoOwner guard;
    p.busy = 55;
    p.arm = partial_arm;
    deny = 1;
    assert(meo_ready_watch(&rejected,&guard,&owner,MEO_TCP_READ) == 55);
    assert(!owner.watch && !tracked && !meo_io_pending);
    deny = 0;
    assert(meo_ready_watch(&rejected,&guard,&owner,MEO_TCP_READ) == 73);
    assert(!owner.watch && !tracked && !meo_io_pending && !meo_tcp_watches);
    reset = 0;
    assert(!meo_tcp_register(&watch.interest) && watch.interest.registered == 1);
    MeoReadyInterest other = {43,8,MEO_TCP_CONNECT,0};
    assert(meo_tcp_register(&other) == WSAENOBUFS && !other.registered);
    meo_tcp_run(NULL);
    assert(reset == 1 && notified == 42);
    MeoIoOperation op = {.backend=&meo_ready_backend,.owner=meo_isolate,.id=42,.phase=MEO_IO_ARMED};
    meo_io_pending = &op;
    owner.watch = &watch;
    assert(meo_io_complete(&meo_ready_backend,42,0,0) == MEO_IO_NOTIFY);
    MeoIoWait wait = {.job=meo_isolate,.id=42};
    meo_io_waits = &wait;
    assert(meo_io_complete(&meo_ready_backend,42,0,0) == MEO_IO_STALE);
    meo_io_collect();
    assert(!wait.expired && deliveries == 1 && !meo_io_waits);
    op.phase = MEO_IO_ARMED;
    meo_io_waits = &wait;
    meo_io_collect();
    assert(wait.expired && deliveries == 2 && !meo_io_waits);
    assert(meo_io_complete(&meo_ready_backend,42,0,0) == MEO_IO_DISCARDED);
    assert(meo_io_pending && meo_tcp_watches);
    assert(!meo_ready_close(&owner).operation && !meo_ready_close(&owner).operation);
    assert(meo_ready_deferred == 1 && meo_tcp_live == 1);
    meo_ready_unwatch(&watch);
    assert(!meo_ready_deferred && !meo_io_pending && !meo_tcp_live && !meo_tcp_watches);
    assert(meo_io_complete(&meo_ready_backend,42,0,0) == MEO_IO_STALE);
    assert(meo_tcp_acquired == 2 && meo_tcp_closed == 2 && meo_tcp_peak == 1);
    other.fd = fd;
    assert(!meo_tcp_setup(&fd).operation);
    owner.handle = fd;
    assert(!meo_tcp_register(&other) && other.registered == 1);
    op.id = other.id;
    op.phase = MEO_IO_ARMED;
    meo_io_pending = &op;
    assert(meo_io_complete(&meo_ready_backend,42,0,0) == MEO_IO_STALE);
    assert(op.phase == MEO_IO_ARMED);
    assert(meo_io_complete(&meo_ready_backend,43,0,0) == MEO_IO_NOTIFY);
    meo_lock();
    meo_io_cancel_wait_locked(NULL, &meo_io_pending);
    meo_unlock();
    assert(op.phase == MEO_IO_CANCELLED && meo_io_pending);
    meo_tcp_unregister(&other);
    meo_io_abandon(other.id);
    assert(!meo_ready_close(&owner).operation);

    meo_io_progress(&meo_ready_backend,"provider drain",1);
    meo_lock(); meo_io_monitor_locked(); meo_unlock();
    assert(handles == 3 && !joined);
    meo_tcp_drain(); meo_tcp_drain();
    assert(!handles && joined == 1 && !reports);
    meo_io_drained = 1;
    meo_lock(); meo_io_monitor_locked(); meo_unlock();

    assert(!meo_tcp_setup(&fd).operation);
    owner.handle = fd;
    MeoNativeBuffer buffer = {storage,3,0};
    MeoIoDestination dst = {3,0,0,meo_isolate,&buffer};
    assert(meo_io_resolve(&dst) == storage);
    dst.epoch = 1; assert(!meo_io_resolve(&dst));
    dst.epoch = 0; dst.offset = 1; assert(!meo_io_resolve(&dst));
    dst.offset = 0; dst.owner = NULL; assert(!meo_io_resolve(&dst));
    assert(meo_ready_transfer(&owner,write_step,&buffer,0,3,10,0).code == 22);
    assert(calls == 1 && !guards);
    expired = 0;
    assert(meo_ready_transfer(&owner,write_step,&buffer,0,2,10,0).value == 2);
    assert(calls == 3 && !guards);
    fail_close = 1;
    assert(meo_ready_close(&owner).code == 73 && !meo_ready_close(&owner).operation);
    assert(meo_tcp_attempts == 4 && meo_tcp_close_errors == 1 && !meo_tcp_live);
    puts("PASS");
    return 0;
}
