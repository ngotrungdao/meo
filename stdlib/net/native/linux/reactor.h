#ifdef VO4_READINESS
static int vo_tcp_queue = -1;
static int vo_tcp_stop = -1;
static int vo_tcp_wait_id(uint64_t *id) {
    struct epoll_event event;
    int rc = epoll_wait(vo_tcp_queue, &event, 1, -1);
    if (rc == 1) *id = event.data.u64;
    return rc;
}
static void vo_tcp_free_queue(void) {
    int stop_fd = vo_tcp_stop; vo_tcp_stop = -1;
    if (stop_fd >= 0 && close(stop_fd)) vo_tcp_cleanup_error("VO4 TCP stop close failed (code ", errno);
    int queue_fd = vo_tcp_queue; vo_tcp_queue = -1;
    if (queue_fd >= 0 && close(queue_fd)) vo_tcp_cleanup_error("VO4 TCP queue close failed (code ", errno);
}
static int vo_tcp_open_queue(void) {
    struct epoll_event stop = {.events = EPOLLIN};
    vo_tcp_queue = epoll_create1(EPOLL_CLOEXEC);
    if (vo_tcp_queue < 0 || (vo_tcp_stop = eventfd(0, EFD_CLOEXEC)) < 0 ||
        epoll_ctl(vo_tcp_queue, EPOLL_CTL_ADD, vo_tcp_stop, &stop)) return errno;
    return 0;
}
static int vo_tcp_change(Vo4ReadyInterest *watch, int add) {
    int writing = watch->kind == VO_TCP_WRITE || watch->kind == VO_TCP_CONNECT;
    int rc;
    do {
        struct epoll_event event = {0};
        event.events = (writing ? EPOLLOUT : EPOLLIN) | EPOLLONESHOT;
        event.data.u64 = watch->id;
        rc = epoll_ctl(vo_tcp_queue, add ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, watch->fd, &event);
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno : 0;
}
static void vo_tcp_stop_queue(void) {
    while (eventfd_write(vo_tcp_stop, 1))
        if (errno != EINTR) abort();
}
#endif
