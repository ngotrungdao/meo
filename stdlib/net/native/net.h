/* Nonblocking socket adapter. The caller owns every published descriptor,
   including a descriptor returned alongside a setup failure. No pointer escapes. */
#ifdef VO4_TCP
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <errno.h>
#include <unistd.h>
#endif
#ifdef _WIN32
typedef SOCKET VoTcpFd;
typedef int VoTcpSize;
#define VO_TCP_INVALID INVALID_SOCKET
#define VO_TCP_ERROR() WSAGetLastError()
#define VO_TCP_BUSY WSAENOBUFS
#define VO_TCP_ARGUMENT WSAEINVAL
#define VO_TCP_TIMEOUT WSAETIMEDOUT
#define VO_TCP_CLOSED WSAENOTSOCK
#define VO_TCP_RETRY(e) ((e) == WSAEWOULDBLOCK)
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
typedef int VoTcpFd;
typedef socklen_t VoTcpSize;
#define VO_TCP_INVALID (-1)
#define VO_TCP_ERROR() errno
#define VO_TCP_BUSY ENOBUFS
#define VO_TCP_ARGUMENT EINVAL
#define VO_TCP_TIMEOUT ETIMEDOUT
#define VO_TCP_CLOSED EBADF
#define VO_TCP_RETRY(e) ((e) == EAGAIN || (e) == EWOULDBLOCK)
#endif
typedef struct { const char *operation; int64_t code, value; } VoTcpResult;
#ifdef VO4_RUNTIME_VALIDATE
static size_t vo_tcp_live;
#endif
static VoTcpResult vo_tcp_error(const char *operation, int code) {
    return (VoTcpResult){operation, code, 0};
}
static VoTcpResult vo_tcp_close_fd(VoTcpFd fd) {
    if (fd != VO_TCP_INVALID) {
#ifdef VO4_RUNTIME_VALIDATE
        /* Count live owners. An OS close failure must never trigger a retry. */
        if (!__atomic_fetch_sub(&vo_tcp_live, 1, __ATOMIC_RELAXED)) abort();
#endif
#ifdef _WIN32
        if (closesocket(fd)) return vo_tcp_error("close", WSAGetLastError());
#else
        if (close(fd)) return vo_tcp_error("close", errno);
#endif
    }
    return (VoTcpResult){0};
}

#ifdef _WIN32
static int vo_tcp_winsock;
static int vo_tcp_start(void) {
    if (vo_tcp_winsock) return 0;
    WSADATA info;
    int code = WSAStartup(MAKEWORD(2, 2), &info);
    if (!code) vo_tcp_winsock = 1;
    return code;
}
static int vo_tcp_shutdown(void) {
    int active = vo_tcp_winsock;
    vo_tcp_winsock = 0;
    return active && WSACleanup() ? WSAGetLastError() : 0;
}
#endif
typedef struct { const char *bytes; size_t length; } VoTcpAddress;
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
#ifdef __linux__
    (*tcp) = socket(storage->ss_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP);
#elif defined(_WIN32)
    (*tcp) = WSASocketW(storage->ss_family, SOCK_STREAM, IPPROTO_TCP, NULL, 0,
                         WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#else
    (*tcp) = socket(storage->ss_family, SOCK_STREAM, IPPROTO_TCP);
#endif
    if ((*tcp) == VO_TCP_INVALID) return vo_tcp_error("socket", VO_TCP_ERROR());
    return vo_tcp_setup(tcp);
}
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
static VoTcpResult vo_tcp_take(VoTcpFd *out, VoTcpFd listener) {
    for (;;) {
#ifdef __linux__
        *out = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
#else
        *out = accept(listener, NULL, NULL);
#endif
        if (*out != VO_TCP_INVALID) return vo_tcp_setup(out);
        int code = VO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!VO_TCP_RETRY(code)) return vo_tcp_error("accept", code);
        return (VoTcpResult){.value = 1};
    }
}
static int vo_tcp_step(VoTcpFd fd, void *data, int count, int writing) {
#if defined(_WIN32)
    return writing ? send(fd, data, count, 0) : recv(fd, data, count, 0);
#else
    return (int)(writing ? send(fd, data, count, MSG_NOSIGNAL) : recv(fd, data, count, 0));
#endif
}
#endif
