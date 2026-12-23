#ifdef VO4_READINESS
static int vo_tcp_queue = -1;

static int vo_tcp_wait_id(uint64_t *id) {
    struct kevent event;
    int rc = kevent(vo_tcp_queue, NULL, 0, &event, 1, NULL);
    if (rc == 1) *id = (uintptr_t)event.udata;
    return rc;
}
static void vo_tcp_free_queue(void) {

    int queue_fd = vo_tcp_queue; vo_tcp_queue = -1;
    if (queue_fd >= 0 && close(queue_fd)) vo_tcp_cleanup_error("VO4 TCP queue close failed (code ", errno);
}
static int vo_tcp_open_queue(void) {
    vo_tcp_queue = kqueue();
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (vo_tcp_queue < 0 || fcntl(vo_tcp_queue, F_SETFD, FD_CLOEXEC) ||
        kevent(vo_tcp_queue, &stop, 1, NULL, 0, NULL)) return errno;
    return 0;
}
static int vo_tcp_change(Vo4ReadyInterest *watch, int add) {
    int writing = watch->kind == VO_TCP_WRITE || watch->kind == VO_TCP_CONNECT;
    int rc;
    do {
        struct kevent event;
        EV_SET(&event, watch->fd, writing ? EVFILT_WRITE : EVFILT_READ,
               add ? EV_ADD | EV_DISPATCH : EV_DELETE, 0, 0, (void *)(uintptr_t)watch->id);
        rc = kevent(vo_tcp_queue, &event, 1, NULL, 0, NULL);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno : 0;
}
static void vo_tcp_stop_queue(void) {
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    while (kevent(vo_tcp_queue, &stop, 1, NULL, 0, NULL))
        if (errno != EINTR) abort();
}
#endif
