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
#define VO4_READINESS
#define VO4_RUNTIME_VALIDATE
#define VO4_SHUTDOWN_TRACE
typedef int VoTcpFd;
/* @ledger */
typedef unsigned long u_long, DWORD;
typedef void *HANDLE, *WSAEVENT;
#define WINAPI
#define VO_TCP_INVALID (-1)
#define VO_TCP_ERROR() 73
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
static void vo_lock(void) { assert(!locked); locked = 1; }
static void vo_unlock(void) { assert(locked); locked = 0; }
#define vo4_ready_lock vo_lock
#define vo4_ready_unlock vo_unlock
static void vo4_ready_report(const char *s, int code) { ++reports; }
static void vo4_ready_notify(uint64_t id) { assert(!locked); notified = id; }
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
#define vo_tcp_start() 0
#define vo_tcp_shutdown() 0
#include "common.h"
#include "lifetime.h"
/* @setup */
/* @finish */
#include "windows/reactor.h"
#include "reactor.h"

typedef int VoObject, VoIsolate, VoReleaseErrors, VoIoNotice;
typedef struct Wait {
    struct Wait *next;
    VoIsolate *job;
    uint64_t id, deadline;
    int expired;
} VoIoWait;
static VoIoWait *vo_io_waits;
static int deliveries;
#define vo_io_drain_releases() ((void)0)
#define vo_task_queue(t,n) (++deliveries)
static VoIsolate isolate, *vo_isolate = &isolate;
typedef struct {
    size_t bytes, pending;
    uint64_t number;
    const char *name;
    int mode, await_disarm, local_ack;
} VoIoBackend;
static VoIoBackend vo_ready_backend = {.await_disarm=1, .local_ack=1};
enum { VO_IO_READY, VO_IO_CANCELLED, VO_IO_ARMED, VO_IO_NOTIFY, VO_IO_EARLY,
       VO_IO_FAILED, VO_IO_INVALID, VO_IO_COMMITTED, VO_IO_STALE, VO_IO_DISCARDED,
       VO_IO_BLOCKING, VO_IO_READINESS };
typedef struct Op {
    struct Op *next;
    VoIoBackend *backend;
    VoIsolate *owner;
    struct { int retired; } *lifetime;
    uint64_t id, started_ms;
    int phase, result, notify, native_code;
    size_t capacity, transferred;
} VoIoOperation;
static VoIoOperation *vo_io_pending;
static size_t vo_io_requests, vo_io_buffer_bytes;
static int vo_closing, vo_worker_count, vo_workers = 1, start_worker;
static int vo_choose_worker_locked(void) {
    assert(locked && !vo_closing);
    return vo_worker_count = start_worker;
}
#define vo_io_free(op) abort()
#define vo_notify_locked(job) abort()
#define vo_io_detach_locked(w,o) (vo_io_waits = NULL)
#define vo_io_withdraw_locked(link,q) abort()
#define VO4_SHUTDOWN_WARNING_MS 20
static uint64_t clock_ms;
#define vo_millis() clock_ms
#define vo_deadline_after(t) (clock_ms + (t))
#define vo_io_sleep_locked(t) (clock_ms = (t))
/* @operations */
static size_t vo_ready_deferred;
static void vo_io_abandon(uint64_t id) {
    assert(!vo_tcp_watches && vo_io_pending && vo_io_pending->id == id);
    vo_io_pending = NULL;
}
#define vo_release_save() 0
#define vo_release_restore(s) ((void)0)
#define vo_release_code vo4_ready_report
/* @owner */
typedef int VoOwner;
static VoIoOperation admission;
static int deny;
static VoReadyWatch *tracked;
static uint64_t vo_io_start(VoIoBackend *backend, size_t capacity, unsigned char **buffer) {
    assert(!vo_io_pending);
    if (deny) return 0;
    admission = (VoIoOperation){.backend=backend,.owner=vo_isolate,.id=41,.phase=VO_IO_ARMED};
    vo_io_pending = &admission;
    return admission.id;
}
static void unwind(void) {
    assert(tracked);
    vo_ready_unwatch(tracked);
    tracked = NULL;
}
#define vo_release_owner unwind
#define vo_track_value(g,w,f,n) (tracked = (w))
/* @watch */
#undef vo_release_owner
static int partial_arm(Vo4ReadyInterest *interest) {
    assert(vo_tcp_register(interest) == 0);
    return 73;
}
typedef struct { unsigned char *bytes; size_t length; uint64_t view_epoch; } VoNativeBuffer;
typedef struct {
    size_t length, offset;
    uint64_t epoch;
    VoIsolate *owner;
    VoNativeBuffer *identity;
} VoIoDestination;
static unsigned char storage[3];
static int expired, calls, guards;
#define vo_co_checkpoint() ((void)0)
#define vo_ready_deadline(t) 100
#define vo_io_capture(dst,w,b,o,l) (*(dst)=(VoIoDestination){l,o,(b)->view_epoch,vo_isolate,b}, ++guards, 1)
#define vo_weak_target(id) (expired ? NULL : (id))
#define vo_io_wait_ready(id,t) (abort(), 0)
#define vo_release_owner() (--guards)
/* @transfer */
static Vo4ReadyResult write_step(Vo4ReadyCall *call) {
    assert(call->input == storage + (calls ? calls - 1 : 0) && call->size == 3 - calls);
    ++calls;
    if (calls == 1) expired = 1;
    return (Vo4ReadyResult){.value=1, .again=1};
}
int main(void) {
    assert(!vo_ready_monitor() && !vo_io_monitor_required);
    start_worker = 1;
    assert(vo_ready_monitor() && vo_io_monitor_required);
    vo_closing = 1;
    assert(!vo_ready_monitor());
    vo_closing = 0;
    assert(probe_acquire(7) && probe_acquire(8) && !probe_acquire(7));
    assert(probe_retire(7) && !probe_retire(7) && live_generation[1]);
    assert(probe_acquire(7) && probe_retire(7) && probe_retire(8));
    assert(acquired == attempted && !live_generation[2]);
    int fd = 7;
    Vo4ReadyProvider p = {.invalid=UINTPTR_MAX, .release=voNetRelease,
                          .disarm=vo_tcp_unregister, .argument=22};
    VoReady owner = {.provider=&p, .isolate=vo_isolate, .handle=fd};
    fail_select = 1;
    assert(vo_tcp_setup(&fd).code == 73 && vo_tcp_live == 1);
    assert(!vo_ready_close(&owner).operation && !vo_ready_close(&owner).operation);
    assert(vo_tcp_attempts == 1 && vo_tcp_closed == 1);
    event_error = 99;
    event_mask = -1; assert(vo_tcp_finish(fd).code == 73);
    event_mask = 0; assert(vo_tcp_finish(fd).code == WSAECONNRESET);
    event_mask = FD_CLOSE; assert(vo_tcp_finish(fd).code == WSAECONNRESET);
    event_mask = FD_CONNECT; assert(vo_tcp_finish(fd).code == 99);
    event_mask |= FD_CLOSE; assert(vo_tcp_finish(fd).code == 99);
    event_error = 0; assert(!vo_tcp_finish(fd).operation);
    event_mask = FD_CONNECT; assert(!vo_tcp_finish(fd).operation);

    VoReadyWatch watch = {{42,fd,VO_TCP_CONNECT,0},&p,&owner};
    fail_event = 1;
    assert(vo_tcp_register(&watch.interest) == 73 && !handles);
    fail_event = -1; fail_thread = 1;
    assert(vo_tcp_register(&watch.interest) == 73 && !handles);
    fail_thread = 0;
    assert(vo_tcp_register(&watch.interest) == 73 && !watch.interest.registered);
    fail_select = 0;
    assert(!vo_tcp_setup(&fd).operation);
    owner.handle = fd;
    VoReadyWatch rejected;
    VoOwner guard;
    p.busy = 55;
    p.arm = partial_arm;
    deny = 1;
    assert(vo_ready_watch(&rejected,&guard,&owner,VO_TCP_READ) == 55);
    assert(!owner.watch && !tracked && !vo_io_pending);
    deny = 0;
    assert(vo_ready_watch(&rejected,&guard,&owner,VO_TCP_READ) == 73);
    assert(!owner.watch && !tracked && !vo_io_pending && !vo_tcp_watches);
    reset = 0;
    assert(!vo_tcp_register(&watch.interest) && watch.interest.registered == 1);
    Vo4ReadyInterest other = {43,8,VO_TCP_CONNECT,0};
    assert(vo_tcp_register(&other) == WSAENOBUFS && !other.registered);
    vo_tcp_run(NULL);
    assert(reset == 1 && notified == 42);
    VoIoOperation op = {.backend=&vo_ready_backend,.owner=vo_isolate,.id=42,.phase=VO_IO_ARMED};
    vo_io_pending = &op;
    owner.watch = &watch;
    assert(vo_io_complete(&vo_ready_backend,42,0,0) == VO_IO_NOTIFY);
    VoIoWait wait = {.job=vo_isolate,.id=42};
    vo_io_waits = &wait;
    assert(vo_io_complete(&vo_ready_backend,42,0,0) == VO_IO_STALE);
    vo_io_collect();
    assert(!wait.expired && deliveries == 1 && !vo_io_waits);
    op.phase = VO_IO_ARMED;
    vo_io_waits = &wait;
    vo_io_collect();
    assert(wait.expired && deliveries == 2 && !vo_io_waits);
    assert(vo_io_complete(&vo_ready_backend,42,0,0) == VO_IO_DISCARDED);
    assert(vo_io_pending && vo_tcp_watches);
    assert(!vo_ready_close(&owner).operation && !vo_ready_close(&owner).operation);
    assert(vo_ready_deferred == 1 && vo_tcp_live == 1);
    vo_ready_unwatch(&watch);
    assert(!vo_ready_deferred && !vo_io_pending && !vo_tcp_live && !vo_tcp_watches);
    assert(vo_io_complete(&vo_ready_backend,42,0,0) == VO_IO_STALE);
    assert(vo_tcp_acquired == 2 && vo_tcp_closed == 2 && vo_tcp_peak == 1);
    other.fd = fd;
    assert(!vo_tcp_setup(&fd).operation);
    owner.handle = fd;
    assert(!vo_tcp_register(&other) && other.registered == 1);
    op.id = other.id;
    op.phase = VO_IO_ARMED;
    vo_io_pending = &op;
    assert(vo_io_complete(&vo_ready_backend,42,0,0) == VO_IO_STALE);
    assert(op.phase == VO_IO_ARMED);
    assert(vo_io_complete(&vo_ready_backend,43,0,0) == VO_IO_NOTIFY);
    vo_lock();
    vo_io_cancel_wait_locked(NULL, &vo_io_pending);
    vo_unlock();
    assert(op.phase == VO_IO_CANCELLED && vo_io_pending);
    vo_tcp_unregister(&other);
    vo_io_abandon(other.id);
    assert(!vo_ready_close(&owner).operation);

    vo_io_progress(&vo_ready_backend,"provider drain",1);
    vo_lock(); vo_io_monitor_locked(); vo_unlock();
    assert(handles == 3 && !joined);
    vo_tcp_drain(); vo_tcp_drain();
    assert(!handles && joined == 1 && !reports);
    vo_io_drained = 1;
    vo_lock(); vo_io_monitor_locked(); vo_unlock();

    assert(!vo_tcp_setup(&fd).operation);
    owner.handle = fd;
    VoNativeBuffer buffer = {storage,3,0};
    VoIoDestination dst = {3,0,0,vo_isolate,&buffer};
    assert(vo_io_resolve(&dst) == storage);
    dst.epoch = 1; assert(!vo_io_resolve(&dst));
    dst.epoch = 0; dst.offset = 1; assert(!vo_io_resolve(&dst));
    dst.offset = 0; dst.owner = NULL; assert(!vo_io_resolve(&dst));
    assert(vo_ready_transfer(&owner,write_step,&buffer,0,3,10,0).code == 22);
    assert(calls == 1 && !guards);
    expired = 0;
    assert(vo_ready_transfer(&owner,write_step,&buffer,0,2,10,0).value == 2);
    assert(calls == 3 && !guards);
    fail_close = 1;
    assert(vo_ready_close(&owner).code == 73 && !vo_ready_close(&owner).operation);
    assert(vo_tcp_attempts == 4 && vo_tcp_close_errors == 1 && !vo_tcp_live);
    puts("PASS");
    return 0;
}
