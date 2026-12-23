#ifdef VO4_READINESS
// vo4:auto
/* Start and finish are separate so the scheduler can arm FD_CONNECT first. */
typedef struct { struct sockaddr_storage storage; VoTcpSize size; } VoTcpTarget;
static VoTcpResult vo_tcp_target(VoTcpFd *out, VoTcpAddress address, int64_t port, VoTcpTarget *target) {
    if (!port) return vo_tcp_error("port", VO_TCP_ARGUMENT);
    return vo_tcp_open(out, address, port, &target->storage, &target->size);
}
static VoTcpResult vo_tcp_begin(VoTcpFd fd, VoTcpTarget *target) {
    if (!connect(fd, (struct sockaddr *)&target->storage, target->size)) return (VoTcpResult){0};
    int code = VO_TCP_ERROR();
#ifdef _WIN32
    if (code == WSAEWOULDBLOCK)
#else
    if (code == EINPROGRESS || code == EINTR)
#endif
        return (VoTcpResult){.value = 1};
    return vo_tcp_error("connect", code);
}
static VoTcpResult vo_tcp_finish(VoTcpFd fd) {
#ifdef _WIN32
    WSANETWORKEVENTS events;
    if (WSAEnumNetworkEvents(fd, NULL, &events)) return vo_tcp_error("connect", WSAGetLastError());
    if (events.iErrorCode[FD_CONNECT_BIT]) return vo_tcp_error("connect", events.iErrorCode[FD_CONNECT_BIT]);
    if (!(events.lNetworkEvents & FD_CONNECT)) return vo_tcp_error("connect", WSAECONNRESET);
#else
    int code;
    VoTcpSize size = sizeof(code);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &code, &size)) return vo_tcp_error("connect", errno);
    if (code) return vo_tcp_error("connect", code);
#endif
    return (VoTcpResult){0};
}
// vo4:end
// vo4:auto
static VoTcpResult voNetConnect(Vo4ReadyCall *call) {
    if (call->phase == 2) return vo_tcp_finish((VoTcpFd)call->created);
    VoTcpResult result = voNetStartup();
    if (result.operation) return result;
    VoTcpFd fd = (VoTcpFd)call->created;
    VoTcpTarget target = {0};
    result = vo_tcp_target(&fd, (VoTcpAddress){call->text, call->size}, call->number, &target);
    call->created = (uintptr_t)fd;
    if (result.operation) return result;
#ifdef _WIN32
    /* Arm FD_CONNECT before connect. Phase one rebuilds only the address. */
    if (!call->phase) return (VoTcpResult){.interest = VO_TCP_CONNECT, .arm = 1};
#endif
    result = vo_tcp_begin(fd, &target);
    if (!result.operation && result.value) result.interest = VO_TCP_CONNECT;
    return result;
}
// vo4:end
#endif
