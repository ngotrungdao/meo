#ifdef MEO_READINESS
static MeoTcpResult meo_tcp_setup(MeoTcpFd *tcp) {
#ifdef MEO_RUNTIME_VALIDATE
    meo_tcp_acquire();
#endif
#ifdef _WIN32
    u_long enabled = 1;
    if (!SetHandleInformation((HANDLE)(*tcp), HANDLE_FLAG_INHERIT, 0)) return meo_tcp_error("socket", GetLastError());
    if (ioctlsocket((*tcp), FIONBIO, &enabled)) return meo_tcp_error("socket", WSAGetLastError());
#else
    if (fcntl((*tcp), F_SETFD, FD_CLOEXEC) || fcntl((*tcp), F_SETFL, O_NONBLOCK))
        return meo_tcp_error("socket", errno);
#endif
    return (MeoTcpResult){0};
}
static MeoTcpResult meo_tcp_address(MeoTcpAddress address, int64_t port,
                               struct sockaddr_storage *storage, MeoTcpSize *size) {
    if (port < 0 || port > 65535) return meo_tcp_error("port", MEO_TCP_ARGUMENT);
    char text[INET6_ADDRSTRLEN];
    if (!address.length || address.length >= sizeof(text) || memchr(address.bytes, 0, address.length))
        return meo_tcp_error("address", MEO_TCP_ARGUMENT);
    memcpy(text, address.bytes, address.length);
    text[address.length] = 0;
    struct sockaddr_in *ipv4 = (struct sockaddr_in *)storage;
    struct sockaddr_in6 *ipv6 = (struct sockaddr_in6 *)storage;
    if (inet_pton(AF_INET, text, &ipv4->sin_addr) == 1) {
        ipv4->sin_family = AF_INET;
        ipv4->sin_port = htons((uint16_t)port);
        *size = sizeof(*ipv4);
    } else if (inet_pton(AF_INET6, text, &ipv6->sin6_addr) == 1) {
        ipv6->sin6_family = AF_INET6;
        ipv6->sin6_port = htons((uint16_t)port);
        *size = sizeof(*ipv6);
    } else return meo_tcp_error("address", MEO_TCP_ARGUMENT);
    return (MeoTcpResult){0};
}
static MeoTcpResult meo_tcp_open(MeoTcpFd *tcp, MeoTcpAddress address, int64_t port,
                               struct sockaddr_storage *storage, MeoTcpSize *size) {
    MeoTcpResult result = meo_tcp_address(address, port, storage, size);
    if (result.operation) return result;
    if (*tcp != MEO_TCP_INVALID) return (MeoTcpResult){0};
    *tcp = MEO_TCP_SOCKET(storage->ss_family);
    if ((*tcp) == MEO_TCP_INVALID) return meo_tcp_error("socket", MEO_TCP_ERROR());
    return meo_tcp_setup(tcp);
}
#endif
