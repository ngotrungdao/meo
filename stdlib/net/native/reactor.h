#ifdef MEO_READINESS
/* The reactor only publishes readiness IDs. All socket transfers run
   nonblocking on the owner, never on a foreign task's stack. */
#ifndef _WIN32
static pthread_t meo_tcp_thread;
static int meo_tcp_started;
static void *meo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
        uint64_t id;
        int rc = meo_tcp_wait_id(&id);
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1) abort();
        if (!id) break;
        meo_ready_notify(id);
    }
    return NULL;
}
static int meo_tcp_start_locked(void) {
    if (meo_tcp_started) return 0;
    int code = meo_tcp_open_queue();
    if (!code) code = pthread_create(&meo_tcp_thread, NULL, meo_tcp_run, NULL);
    if (code) meo_tcp_free_queue(); else meo_tcp_started = 1;
    return code;
}
static int meo_tcp_arm(MeoReadyInterest *watch) {
    meo_ready_lock();
    int code = meo_tcp_start_locked();
    meo_ready_unlock();
    if (!code) code = meo_tcp_change(watch, 1);
    watch->registered = !code;
    return code;
}
static void meo_tcp_disarm(MeoReadyInterest *watch) {
    if (meo_tcp_change(watch, 0)) abort();
}
static void meo_tcp_join(void) {
    if (!meo_tcp_started) return;
    meo_tcp_trace("wake");
    meo_tcp_stop_queue();
    meo_tcp_trace("join");
    if (pthread_join(meo_tcp_thread, NULL)) abort();
    meo_tcp_started = 0;
    meo_tcp_free_queue();
    meo_tcp_trace("disposed");
}
#endif
#ifdef MEO_RUNTIME_VALIDATE
static size_t meo_tcp_watches;
#endif
static int meo_tcp_register(MeoReadyInterest *watch) {
    int code = meo_tcp_arm(watch);
#ifdef MEO_RUNTIME_VALIDATE
    if (!code) __atomic_fetch_add(&meo_tcp_watches, 1, __ATOMIC_RELAXED);
#endif
    return code;
}
static void meo_tcp_unregister(MeoReadyInterest *watch) {
    meo_tcp_disarm(watch);
#ifdef MEO_RUNTIME_VALIDATE
    if (!__atomic_fetch_sub(&meo_tcp_watches, 1, __ATOMIC_RELAXED)) abort();
#endif
}
static void meo_tcp_drain(void) {
    meo_tcp_join();
#ifdef MEO_RUNTIME_VALIDATE
    if (meo_tcp_live || meo_tcp_watches || meo_tcp_started || meo_tcp_cleanup_errors ||
        meo_tcp_acquired != meo_tcp_attempts || meo_tcp_attempts != meo_tcp_closed + meo_tcp_close_errors ||
        meo_tcp_close_errors) abort();
#endif
}
#endif
