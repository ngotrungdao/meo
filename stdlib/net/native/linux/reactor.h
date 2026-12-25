#ifdef MEO_READINESS
static int meo_tcp_queue = -1;
static int meo_tcp_stop = -1;
static int meo_tcp_wait_id(uint64_t *id) {
    struct epoll_event event;
    int rc = epoll_wait(meo_tcp_queue, &event, 1, -1);
    if (rc == 1) *id = event.data.u64;
    return rc;
}
static void meo_tcp_free_queue(void) {
    int stop_fd = meo_tcp_stop; meo_tcp_stop = -1;
    if (stop_fd >= 0 && close(stop_fd)) meo_tcp_cleanup_error("MEO TCP stop close failed (code ", errno);
    int queue_fd = meo_tcp_queue; meo_tcp_queue = -1;
    if (queue_fd >= 0 && close(queue_fd)) meo_tcp_cleanup_error("MEO TCP queue close failed (code ", errno);
}
static int meo_tcp_open_queue(void) {
    struct epoll_event stop = {.events = EPOLLIN};
    meo_tcp_queue = epoll_create1(EPOLL_CLOEXEC);
    if (meo_tcp_queue < 0 || (meo_tcp_stop = eventfd(0, EFD_CLOEXEC)) < 0 ||
        epoll_ctl(meo_tcp_queue, EPOLL_CTL_ADD, meo_tcp_stop, &stop)) return errno;
    return 0;
}
static int meo_tcp_change(MeoReadyInterest *watch, int add) {
    int writing = watch->kind == MEO_TCP_WRITE || watch->kind == MEO_TCP_CONNECT;
    int rc;
    do {
        struct epoll_event event = {0};
        event.events = (writing ? EPOLLOUT : EPOLLIN) | EPOLLONESHOT;
        event.data.u64 = watch->id;
        rc = epoll_ctl(meo_tcp_queue, add ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, watch->fd, &event);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno : 0;
}
static void meo_tcp_stop_queue(void) {
    while (eventfd_write(meo_tcp_stop, 1))
        if (errno != EINTR) abort();
}
#endif
