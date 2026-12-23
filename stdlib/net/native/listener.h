#ifdef VO4_READINESS
// vo4:auto
static VoTcpResult vo_tcp_listen(VoTcpFd *out, VoTcpAddress address, int64_t port) {
    struct sockaddr_storage storage = {0};
    VoTcpSize size;
    VoTcpResult result = vo_tcp_open(out, address, port, &storage, &size);
    if (result.operation) return result;
    int enabled = 1;
    if (storage.ss_family == AF_INET6 && setsockopt((*out), IPPROTO_IPV6, IPV6_V6ONLY,
                                                   (const char *)&enabled, sizeof(enabled)))
        return vo_tcp_error("socket", VO_TCP_ERROR());
#ifdef _WIN32
    if (setsockopt((*out), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&enabled, sizeof(enabled)))
        return vo_tcp_error("socket", WSAGetLastError());
#endif
    if (bind((*out), (struct sockaddr *)&storage, size)) return vo_tcp_error("bind", VO_TCP_ERROR());
    if (listen((*out), SOMAXCONN)) return vo_tcp_error("listen", VO_TCP_ERROR());
    return result;
}
// vo4:end
// vo4:auto
static VoTcpResult vo_tcp_port(VoTcpFd *tcp) {
    if ((*tcp) == VO_TCP_INVALID)
        return vo_tcp_error("localPort", VO_TCP_CLOSED);
    struct sockaddr_storage storage;
    VoTcpSize size = sizeof(storage);
    if (getsockname((*tcp), (struct sockaddr *)&storage, &size)) return vo_tcp_error("localPort", VO_TCP_ERROR());
    uint16_t port = storage.ss_family == AF_INET ? ((struct sockaddr_in *)&storage)->sin_port :
                                                   ((struct sockaddr_in6 *)&storage)->sin6_port;
    return (VoTcpResult){.value = ntohs(port)};
}

// vo4:end
// vo4:auto
static VoTcpResult voNetListen(Vo4ReadyCall *call) {
    VoTcpResult result = voNetStartup();
    if (result.operation) return result;
    VoTcpFd fd = (VoTcpFd)call->created;
    result = vo_tcp_listen(&fd, (VoTcpAddress){call->text, call->size}, call->number);
    call->created = (uintptr_t)fd;
    return result;
}
// vo4:end
// vo4:auto
static VoTcpResult voNetPort(Vo4ReadyCall *call) {
    VoTcpFd fd = (VoTcpFd)call->handle;
    return vo_tcp_port(&fd);
}
// vo4:end
#endif
