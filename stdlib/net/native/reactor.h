#ifdef VO4_READINESS
/* The reactor only publishes readiness IDs. All socket transfers run
   nonblocking on the owner, never on a foreign task's stack. */
#ifndef _WIN32
static pthread_t vo_tcp_thread;
static int vo_tcp_started;
static void *vo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
        uint64_t id;
        int rc = vo_tcp_wait_id(&id);
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1) abort();
        if (!id) break;
        vo4_ready_notify(id);
    }
    return NULL;
}
static int vo_tcp_start_locked(void) {
    if (vo_tcp_started) return 0;
    int code = vo_tcp_open_queue();
    if (!code) code = pthread_create(&vo_tcp_thread, NULL, vo_tcp_run, NULL);
    if (code) vo_tcp_free_queue(); else vo_tcp_started = 1;
    return code;
}
static int vo_tcp_arm(Vo4ReadyInterest *watch) {
    vo4_ready_lock();
    int code = vo_tcp_start_locked();
    vo4_ready_unlock();
    if (!code) code = vo_tcp_change(watch, 1);
    watch->registered = !code;
    return code;
}
static void vo_tcp_disarm(Vo4ReadyInterest *watch) {
    if (vo_tcp_change(watch, 0)) abort();
}
static void vo_tcp_join(void) {
    if (!vo_tcp_started) return;
    vo_tcp_trace("wake");
    vo_tcp_stop_queue();
    vo_tcp_trace("join");
    if (pthread_join(vo_tcp_thread, NULL)) abort();
    vo_tcp_started = 0;
    vo_tcp_free_queue();
    vo_tcp_trace("disposed");
}
#endif
#ifdef VO4_RUNTIME_VALIDATE
static size_t vo_tcp_watches;
#endif
static int vo_tcp_register(Vo4ReadyInterest *watch) {
    int code = vo_tcp_arm(watch);
#ifdef VO4_RUNTIME_VALIDATE
    if (!code) __atomic_fetch_add(&vo_tcp_watches, 1, __ATOMIC_RELAXED);
#endif
    return code;
}
static void vo_tcp_unregister(Vo4ReadyInterest *watch) {
    vo_tcp_disarm(watch);
#ifdef VO4_RUNTIME_VALIDATE
    if (!__atomic_fetch_sub(&vo_tcp_watches, 1, __ATOMIC_RELAXED)) abort();
#endif
}
static void vo_tcp_drain(void) {
    vo_tcp_join();
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_tcp_live || vo_tcp_watches || vo_tcp_started || vo_tcp_cleanup_errors ||
        vo_tcp_acquired != vo_tcp_attempts || vo_tcp_attempts != vo_tcp_closed + vo_tcp_close_errors ||
        vo_tcp_close_errors) abort();
#endif
}
#endif
