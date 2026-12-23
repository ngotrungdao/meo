#ifdef VO4_READINESS
static VoTcpResult vo_tcp_setup(VoTcpFd *tcp) {
#ifdef VO4_RUNTIME_VALIDATE
    __atomic_fetch_add(&vo_tcp_live, 1, __ATOMIC_RELAXED);
#endif
#ifdef _WIN32
    u_long enabled = 1;
    if (!SetHandleInformation((HANDLE)(*tcp), HANDLE_FLAG_INHERIT, 0)) return vo_tcp_error("socket", GetLastError());
    if (ioctlsocket((*tcp), FIONBIO, &enabled)) return vo_tcp_error("socket", WSAGetLastError());
#else
    if (fcntl((*tcp), F_SETFD, FD_CLOEXEC) || fcntl((*tcp), F_SETFL, O_NONBLOCK))
        return vo_tcp_error("socket", errno);
#endif
    return (VoTcpResult){0};
}
static VoTcpResult vo_tcp_open(VoTcpFd *tcp, VoTcpAddress address, int64_t port,
                               struct sockaddr_storage *storage, VoTcpSize *size) {
    if (port < 0 || port > 65535) return vo_tcp_error("port", VO_TCP_ARGUMENT);
    char text[INET6_ADDRSTRLEN];
    if (!address.length || address.length >= sizeof(text) || memchr(address.bytes, 0, address.length))
        return vo_tcp_error("address", VO_TCP_ARGUMENT);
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
    } else return vo_tcp_error("address", VO_TCP_ARGUMENT);
    if (*tcp != VO_TCP_INVALID) return (VoTcpResult){0};
    *tcp = VO_TCP_SOCKET(storage->ss_family);
    if ((*tcp) == VO_TCP_INVALID) return vo_tcp_error("socket", VO_TCP_ERROR());
    return vo_tcp_setup(tcp);
}
#endif
