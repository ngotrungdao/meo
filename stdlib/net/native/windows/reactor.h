#ifdef VO4_READINESS
/* The reactor only publishes readiness IDs. All socket transfers run
   nonblocking on the owner, never on a foreign task's stack. */
static HANDLE vo_tcp_thread;
static int vo_tcp_started;
static WSAEVENT vo_tcp_events[WSA_MAXIMUM_WAIT_EVENTS];
static uint64_t vo_tcp_ids[WSA_MAXIMUM_WAIT_EVENTS];
static DWORD WINAPI vo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
        DWORD index = WSAWaitForMultipleEvents(WSA_MAXIMUM_WAIT_EVENTS, vo_tcp_events, FALSE, WSA_INFINITE, FALSE);
        if (index == WSA_WAIT_FAILED) abort();
        index -= WSA_WAIT_EVENT_0;
        if (!index) break;
        vo4_ready_lock();
        /* A cancelled watch may have been replaced since the wait returned. */
        uint64_t id = vo_tcp_ids[index];
        DWORD state = WSAWaitForMultipleEvents(1, &vo_tcp_events[index], FALSE, 0, FALSE);
        if (state == WSA_WAIT_FAILED) abort();
        /* A replacement can become signalled just after a timeout. Do not
           clear its event unless this iteration actually observed it. */
        if (state == WSA_WAIT_TIMEOUT) id = 0;
        else if (!WSAResetEvent(vo_tcp_events[index])) abort();
        vo4_ready_unlock();
        if (id) vo4_ready_notify(id);
    }
    return 0;
}
static void vo_tcp_free_events(void) {
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        if (vo_tcp_ids[i]) abort();
        WSAEVENT event = vo_tcp_events[i];
        vo_tcp_events[i] = NULL;
        if (event && !WSACloseEvent(event)) vo_tcp_cleanup_error("VO4 TCP event close failed (code ", WSAGetLastError());
    }
}
static int vo_tcp_start_locked(void) {
    if (vo_tcp_started) return 0;
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        vo_tcp_events[i] = WSACreateEvent();
        if (!vo_tcp_events[i]) {
            int code = WSAGetLastError(); vo_tcp_free_events(); return code;
        }
    }
    vo_tcp_thread = CreateThread(NULL, 0, vo_tcp_run, NULL, 0, NULL);
    if (!vo_tcp_thread) { int code = GetLastError(); vo_tcp_free_events(); return code; }
    vo_tcp_started = 1;
    return 0;
}
static int vo_tcp_arm(Vo4ReadyInterest *watch) {
    long mask = watch->kind == VO_TCP_CONNECT ? FD_CONNECT : watch->kind == VO_TCP_ACCEPT ? FD_ACCEPT :
                watch->kind == VO_TCP_READ ? FD_READ : FD_WRITE;
    vo4_ready_lock();
    int code = vo_tcp_start_locked();
    if (!code) {
        int i = 1;
        while (i < WSA_MAXIMUM_WAIT_EVENTS && vo_tcp_ids[i]) ++i;
        if (i == WSA_MAXIMUM_WAIT_EVENTS) code = WSAENOBUFS;
        else if (WSAEventSelect(watch->fd, vo_tcp_events[i], mask | FD_CLOSE)) code = WSAGetLastError();
        else { vo_tcp_ids[i] = watch->id; watch->registered = i; }
    }
    vo4_ready_unlock();
    return code;
}
static void vo_tcp_disarm(Vo4ReadyInterest *watch) {
    int i = watch->registered;
    vo4_ready_lock();
    if (vo_tcp_ids[i] != watch->id || WSAEventSelect(watch->fd, NULL, 0) || !WSAResetEvent(vo_tcp_events[i])) abort();
    vo_tcp_ids[i] = 0;
    vo4_ready_unlock();
}
static void vo_tcp_join(void) {
    if (vo_tcp_started) {
        vo_tcp_trace("wake");
        if (!WSASetEvent(vo_tcp_events[0])) abort();
        vo_tcp_trace("join");
        if (WaitForSingleObject(vo_tcp_thread, INFINITE) != WAIT_OBJECT_0) abort();
        vo_tcp_started = 0;
        if (!CloseHandle(vo_tcp_thread)) vo_tcp_cleanup_error("VO4 TCP thread close failed (code ", GetLastError());
        vo_tcp_thread = NULL;
        vo_tcp_free_events();
        vo_tcp_trace("disposed");
    }
    int code = vo_tcp_shutdown();
    if (code) vo_tcp_cleanup_error("VO4 TCP shutdown failed (code ", code);
}
#endif
