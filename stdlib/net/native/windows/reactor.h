#ifdef MEO_READINESS
/* The reactor only publishes readiness IDs. All socket transfers run
   nonblocking on the owner, never on a foreign task's stack. */
static HANDLE meo_tcp_thread;
static int meo_tcp_started;
static WSAEVENT meo_tcp_events[WSA_MAXIMUM_WAIT_EVENTS];
static uint64_t meo_tcp_ids[WSA_MAXIMUM_WAIT_EVENTS];
static DWORD WINAPI meo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
        DWORD index = WSAWaitForMultipleEvents(WSA_MAXIMUM_WAIT_EVENTS, meo_tcp_events, FALSE, WSA_INFINITE, FALSE);
        if (index == WSA_WAIT_FAILED) abort();
        index -= WSA_WAIT_EVENT_0;
        if (!index) break;
        meo_ready_lock();
        /* A cancelled watch may have been replaced since the wait returned. */
        uint64_t id = meo_tcp_ids[index];
        DWORD state = WSAWaitForMultipleEvents(1, &meo_tcp_events[index], FALSE, 0, FALSE);
        if (state == WSA_WAIT_FAILED) abort();
        /* A replacement can become signalled just after a timeout. Do not
           clear its event unless this iteration actually observed it. */
        if (state == WSA_WAIT_TIMEOUT) id = 0;
        else if (!WSAResetEvent(meo_tcp_events[index])) abort();
        meo_ready_unlock();
        if (id) meo_ready_notify(id);
    }
    return 0;
}
static void meo_tcp_free_events(void) {
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        if (meo_tcp_ids[i]) abort();
        WSAEVENT event = meo_tcp_events[i];
        meo_tcp_events[i] = NULL;
        if (event && !WSACloseEvent(event)) meo_tcp_cleanup_error("MEO TCP event close failed (code ", WSAGetLastError());
    }
}
static int meo_tcp_start_locked(void) {
    if (meo_tcp_started) return 0;
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        meo_tcp_events[i] = WSACreateEvent();
        if (!meo_tcp_events[i]) {
            int code = WSAGetLastError(); meo_tcp_free_events(); return code;
        }
    }
    meo_tcp_thread = CreateThread(NULL, 0, meo_tcp_run, NULL, 0, NULL);
    if (!meo_tcp_thread) { int code = GetLastError(); meo_tcp_free_events(); return code; }
    meo_tcp_started = 1;
    return 0;
}
static int meo_tcp_arm(MeoReadyInterest *watch) {
    long mask = watch->kind == MEO_TCP_CONNECT ? FD_CONNECT : watch->kind == MEO_TCP_ACCEPT ? FD_ACCEPT :
                watch->kind == MEO_TCP_READ ? FD_READ : FD_WRITE;
    meo_ready_lock();
    int code = meo_tcp_start_locked();
    if (!code) {
        int i = 1;
        while (i < WSA_MAXIMUM_WAIT_EVENTS && meo_tcp_ids[i]) ++i;
        if (i == WSA_MAXIMUM_WAIT_EVENTS) code = WSAENOBUFS;
        else if (WSAEventSelect(watch->fd, meo_tcp_events[i], mask | FD_CLOSE)) code = WSAGetLastError();
        else { meo_tcp_ids[i] = watch->id; watch->registered = i; }
    }
    meo_ready_unlock();
    return code;
}
static void meo_tcp_disarm(MeoReadyInterest *watch) {
    int i = watch->registered;
    meo_ready_lock();
    if (meo_tcp_ids[i] != watch->id || WSAEventSelect(watch->fd, NULL, 0) || !WSAResetEvent(meo_tcp_events[i])) abort();
    meo_tcp_ids[i] = 0;
    meo_ready_unlock();
}
static void meo_tcp_join(void) {
    if (meo_tcp_started) {
        meo_tcp_trace("wake");
        if (!WSASetEvent(meo_tcp_events[0])) abort();
        meo_tcp_trace("join");
        if (WaitForSingleObject(meo_tcp_thread, INFINITE) != WAIT_OBJECT_0) abort();
        meo_tcp_started = 0;
        if (!CloseHandle(meo_tcp_thread)) meo_tcp_cleanup_error("MEO TCP thread close failed (code ", GetLastError());
        meo_tcp_thread = NULL;
        meo_tcp_free_events();
        meo_tcp_trace("disposed");
    }
    int code = meo_tcp_shutdown();
    if (code) meo_tcp_cleanup_error("MEO TCP shutdown failed (code ", code);
}
#endif
