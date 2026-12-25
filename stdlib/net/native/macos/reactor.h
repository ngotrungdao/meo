#ifdef MEO_READINESS
static int meo_tcp_queue = -1;

static int meo_tcp_wait_id(uint64_t *id) {
    struct kevent event;
    int rc = kevent(meo_tcp_queue, NULL, 0, &event, 1, NULL);
    if (rc == 1) *id = (uintptr_t)event.udata;
    return rc;
}
static void meo_tcp_free_queue(void) {

    int queue_fd = meo_tcp_queue; meo_tcp_queue = -1;
    if (queue_fd >= 0 && close(queue_fd)) meo_tcp_cleanup_error("MEO TCP queue close failed (code ", errno);
}
static int meo_tcp_open_queue(void) {
    meo_tcp_queue = kqueue();
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (meo_tcp_queue < 0 || fcntl(meo_tcp_queue, F_SETFD, FD_CLOEXEC) ||
        kevent(meo_tcp_queue, &stop, 1, NULL, 0, NULL)) return errno;
    return 0;
}
static int meo_tcp_change(MeoReadyInterest *watch, int add) {
    int writing = watch->kind == MEO_TCP_WRITE || watch->kind == MEO_TCP_CONNECT;
    int rc;
    do {
        struct kevent event;
        EV_SET(&event, watch->fd, writing ? EVFILT_WRITE : EVFILT_READ,
               add ? EV_ADD | EV_DISPATCH : EV_DELETE, 0, 0, (void *)(uintptr_t)watch->id);
        rc = kevent(meo_tcp_queue, &event, 1, NULL, 0, NULL);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno : 0;
}
static void meo_tcp_stop_queue(void) {
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    while (kevent(meo_tcp_queue, &stop, 1, NULL, 0, NULL))
        if (errno != EINTR) abort();
}
#endif
