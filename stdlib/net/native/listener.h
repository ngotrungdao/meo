#ifdef MEO_READINESS
// meo:auto
static MeoTcpResult meo_tcp_listen(MeoTcpFd *out, MeoTcpAddress address, int64_t port) {
    struct sockaddr_storage storage = {0};
    MeoTcpSize size;
    MeoTcpResult result = meo_tcp_open(out, address, port, &storage, &size);
    if (result.operation) return result;
    int enabled = 1;
    if (storage.ss_family == AF_INET6 && setsockopt((*out), IPPROTO_IPV6, IPV6_V6ONLY,
                                                   (const char *)&enabled, sizeof(enabled)))
        return meo_tcp_error("socket", MEO_TCP_ERROR());
#ifdef _WIN32
    if (setsockopt((*out), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&enabled, sizeof(enabled)))
        return meo_tcp_error("socket", WSAGetLastError());
#endif
    if (bind((*out), (struct sockaddr *)&storage, size)) return meo_tcp_error("bind", MEO_TCP_ERROR());
    if (listen((*out), SOMAXCONN)) return meo_tcp_error("listen", MEO_TCP_ERROR());
    return result;
}
// meo:end
// meo:auto
static MeoTcpResult meo_tcp_port(MeoTcpFd *tcp) {
    if ((*tcp) == MEO_TCP_INVALID)
        return meo_tcp_error("localPort", MEO_TCP_CLOSED);
    struct sockaddr_storage storage;
    MeoTcpSize size = sizeof(storage);
    if (getsockname((*tcp), (struct sockaddr *)&storage, &size)) return meo_tcp_error("localPort", MEO_TCP_ERROR());
    uint16_t port = storage.ss_family == AF_INET ? ((struct sockaddr_in *)&storage)->sin_port :
                                                   ((struct sockaddr_in6 *)&storage)->sin6_port;
    return (MeoTcpResult){.value = ntohs(port)};
}

// meo:end
// meo:auto
static MeoTcpResult meoNetListen(MeoReadyCall *call) {
    MeoTcpResult result = meoNetStartup();
    if (result.operation) return result;
    MeoTcpFd fd = (MeoTcpFd)call->created;
    result = meo_tcp_listen(&fd, (MeoTcpAddress){call->text, call->size}, call->number);
    call->created = (uintptr_t)fd;
    return result;
}
// meo:end
// meo:auto
static MeoTcpResult meoNetPort(MeoReadyCall *call) {
    MeoTcpFd fd = (MeoTcpFd)call->handle;
    return meo_tcp_port(&fd);
}
// meo:end
#endif
