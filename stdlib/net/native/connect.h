#ifdef MEO_READINESS
// meo:auto
/* Start and finish are separate so the scheduler can arm FD_CONNECT first. */
typedef struct { struct sockaddr_storage storage; MeoTcpSize size; } MeoTcpTarget;
static MeoTcpResult meo_tcp_target(MeoTcpFd *out, MeoTcpAddress address, int64_t port, MeoTcpTarget *target) {
    if (!port) return meo_tcp_error("port", MEO_TCP_ARGUMENT);
    return meo_tcp_open(out, address, port, &target->storage, &target->size);
}
static MeoTcpResult meo_tcp_begin(MeoTcpFd fd, MeoTcpTarget *target) {
    if (!connect(fd, (struct sockaddr *)&target->storage, target->size)) return (MeoTcpResult){0};
    int code = MEO_TCP_ERROR();
#ifdef _WIN32
    if (code == WSAEWOULDBLOCK)
#else
    if (code == EINPROGRESS || code == EINTR)
#endif
        return (MeoTcpResult){.value = 1};
    return meo_tcp_error("connect", code);
}
static MeoTcpResult meo_tcp_finish(MeoTcpFd fd) {
#ifdef _WIN32
    WSANETWORKEVENTS events;
    if (WSAEnumNetworkEvents(fd, NULL, &events)) return meo_tcp_error("connect", WSAGetLastError());
    if (!(events.lNetworkEvents & FD_CONNECT)) return meo_tcp_error("connect", WSAECONNRESET);
    if (events.iErrorCode[FD_CONNECT_BIT]) return meo_tcp_error("connect", events.iErrorCode[FD_CONNECT_BIT]);
#else
    int code;
    MeoTcpSize size = sizeof(code);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &code, &size)) return meo_tcp_error("connect", errno);
    if (code) return meo_tcp_error("connect", code);
#endif
    return (MeoTcpResult){0};
}
// meo:end
// meo:auto
static MeoTcpResult meoNetConnect(MeoReadyCall *call) {
    if (call->phase == 2) return meo_tcp_finish((MeoTcpFd)call->created);
    MeoTcpResult result = meoNetStartup();
    if (result.operation) return result;
    MeoTcpFd fd = (MeoTcpFd)call->created;
    MeoTcpTarget target = {0};
    result = meo_tcp_target(&fd, (MeoTcpAddress){call->text, call->size}, call->number, &target);
    call->created = (uintptr_t)fd;
    if (result.operation) return result;
#ifdef _WIN32
    /* Arm FD_CONNECT before connect. Phase one rebuilds only the address. */
    if (!call->phase) return (MeoTcpResult){.interest = MEO_TCP_CONNECT, .arm = 1};
#endif
    result = meo_tcp_begin(fd, &target);
    if (!result.operation && result.value) result.interest = MEO_TCP_CONNECT;
    return result;
}
// meo:end
#endif
