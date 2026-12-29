#ifdef MEO_READINESS
#ifndef _WIN32
#include <netinet/tcp.h>
#endif
// meo:auto
static MeoTcpResult meoNetNoDelay(MeoReadyCall *call) {
    int enable = 1;
    if (setsockopt((MeoTcpFd)call->handle, IPPROTO_TCP, TCP_NODELAY, (const char *)&enable, sizeof enable))
        return meo_tcp_error("noDelay", MEO_TCP_ERROR());
    return (MeoTcpResult){0};
}
// meo:end
// meo:auto
static MeoTcpResult meoNetKeepAlive(MeoReadyCall *call) {
    int enable = 1;
    if (setsockopt((MeoTcpFd)call->handle, SOL_SOCKET, SO_KEEPALIVE, (const char *)&enable, sizeof enable))
        return meo_tcp_error("keepAlive", MEO_TCP_ERROR());
    return (MeoTcpResult){0};
}
// meo:end
// meo:auto
static MeoTcpResult meoNetShutdownWrite(MeoReadyCall *call) {
#ifdef _WIN32
    int how = SD_SEND;
#else
    int how = SHUT_WR;
#endif
    if (shutdown((MeoTcpFd)call->handle, how)) return meo_tcp_error("shutdown", MEO_TCP_ERROR());
    return (MeoTcpResult){0};
}
// meo:end
// meo:auto
static MeoTcpResult meoDatagramOpen(MeoReadyCall *call, int peer) {
    MeoTcpResult result = meoNetStartup();
    if (result.operation) return result;
    struct sockaddr_storage storage = {0};
    MeoTcpSize n;
    if (peer && !call->number) return meo_tcp_error("port", MEO_TCP_ARGUMENT);
    result = meo_tcp_address((MeoTcpAddress){call->text, call->size}, call->number, &storage, &n);
    if (result.operation) return result;
#ifdef _WIN32
    MeoTcpFd fd = WSASocketW(storage.ss_family, SOCK_DGRAM, IPPROTO_UDP, NULL, 0,
                            WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#else
    MeoTcpFd fd = socket(storage.ss_family, SOCK_DGRAM, IPPROTO_UDP);
#endif
    if (fd == MEO_TCP_INVALID) return meo_tcp_error("socket", MEO_TCP_ERROR());
    call->created = (uintptr_t)fd;
    result = meo_tcp_setup(&fd);
    if (result.operation) return result;
    int rc = peer ? connect(fd, (struct sockaddr *)&storage, n) : bind(fd, (struct sockaddr *)&storage, n);
    if (rc) return meo_tcp_error(peer ? "connect" : "bind", MEO_TCP_ERROR());
    return (MeoTcpResult){0};
}
// meo:end
// meo:auto
static MeoTcpResult meoNetUdpBind(MeoReadyCall *call) { return meoDatagramOpen(call, 0); }
// meo:end
// meo:auto
static MeoTcpResult meoNetUdpPeer(MeoReadyCall *call) { return meoDatagramOpen(call, 1); }
// meo:end
// meo:auto
static MeoTcpResult meoNetUdpReceive(MeoReadyCall *call) {
    int cap = call->size > 65535 ? 65535 : (int)call->size;
    MeoTcpFd fd = (MeoTcpFd)call->handle;
#ifdef _WIN32
    int n = recv(fd, (char *)call->output, cap, 0);
    if (n < 0 && WSAGetLastError() == WSAEMSGSIZE) return meo_tcp_error("truncated", WSAEMSGSIZE);
#else
    struct iovec v = {call->output, (size_t)cap};
    struct msghdr message = {0};
    message.msg_iov = &v;
    message.msg_iovlen = 1;
    int n = (int)recvmsg(fd, &message, 0);
    if (n >= 0 && (message.msg_flags & MSG_TRUNC)) return meo_tcp_error("truncated", EMSGSIZE);
#endif
    if (n >= 0) return (MeoTcpResult){.value = n};
    int code = MEO_TCP_ERROR();
    if (MEO_TCP_RETRY(code)) return (MeoTcpResult){.interest = MEO_TCP_READ};
    return meo_tcp_error("receive", code);
}
// meo:end
// meo:auto
static MeoTcpResult meoNetUdpSend(MeoReadyCall *call) {
    if (call->size > 65507) return meo_tcp_error("datagram", MEO_TCP_ARGUMENT);
    int n = (int)send((MeoTcpFd)call->handle, (const char *)call->input, (int)call->size, 0);
    if (n < 0) {
        int code = MEO_TCP_ERROR();
        if (MEO_TCP_RETRY(code)) return (MeoTcpResult){.interest = MEO_TCP_WRITE};
        return meo_tcp_error("send", code);
    }
    if ((size_t)n != call->size) return meo_tcp_error("partial", MEO_TCP_ARGUMENT);
    return (MeoTcpResult){.value = n};
}
// meo:end
#endif
