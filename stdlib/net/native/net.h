/* Nonblocking socket adapter. The caller owns every published descriptor,
   including a descriptor returned alongside a setup failure. No pointer escapes. */
#ifdef VO4_READINESS
#include <limits.h>
#ifndef _WIN32
#include <pthread.h>
#endif
#ifndef _WIN32
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sys/epoll.h>
#include <sys/eventfd.h>
#endif
#endif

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
typedef Vo4ReadyResult VoTcpResult;
enum { VO_TCP_CONNECT = 1, VO_TCP_ACCEPT, VO_TCP_READ, VO_TCP_WRITE };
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
    if (*tcp != VO_TCP_INVALID) return (VoTcpResult){0};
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
// vo4:end
/* The reactor only publishes readiness IDs. All socket transfers run
   nonblocking on the owner, never on a foreign task's stack. */
#ifdef _WIN32
static HANDLE vo_tcp_thread;
#else
static pthread_t vo_tcp_thread;
#endif
static int vo_tcp_started;
#ifdef _WIN32
static WSAEVENT vo_tcp_events[WSA_MAXIMUM_WAIT_EVENTS];
static uint64_t vo_tcp_ids[WSA_MAXIMUM_WAIT_EVENTS];
static DWORD WINAPI vo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
        DWORD index = WSAWaitForMultipleEvents(WSA_MAXIMUM_WAIT_EVENTS, vo_tcp_events, FALSE, WSA_INFINITE, FALSE);
        if (index == WSA_WAIT_FAILED) abort();
        index -= WSA_WAIT_EVENT_0;
        if (!index) break;
        vo4_ready_lock();
        /* A cancelled watch may have been replaced since the wait returned. */
        uint64_t id = vo_tcp_ids[index];
        DWORD state = WSAWaitForMultipleEvents(1, &vo_tcp_events[index], FALSE, 0, FALSE);
        if (state == WSA_WAIT_FAILED) abort();
        if (state == WSA_WAIT_TIMEOUT) id = 0;
        if (!WSAResetEvent(vo_tcp_events[index])) abort();
        vo4_ready_unlock();
        if (id) vo4_ready_notify(id);
    }
    return 0;
}
static void vo_tcp_free_events(void) {
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        if (vo_tcp_ids[i]) abort();
        WSAEVENT event = vo_tcp_events[i];
        vo_tcp_events[i] = NULL;
        if (event && !WSACloseEvent(event)) vo4_ready_report("VO4 TCP event close failed (code ", WSAGetLastError());
    }
}
static int vo_tcp_start_locked(void) {
    if (vo_tcp_started) return 0;
    for (int i = 0; i < WSA_MAXIMUM_WAIT_EVENTS; ++i) {
        vo_tcp_events[i] = WSACreateEvent();
        if (!vo_tcp_events[i]) {
            int code = WSAGetLastError(); vo_tcp_free_events(); return code;
        }
    }
    vo_tcp_thread = CreateThread(NULL, 0, vo_tcp_run, NULL, 0, NULL);
    if (!vo_tcp_thread) { int code = GetLastError(); vo_tcp_free_events(); return code; }
    vo_tcp_started = 1;
    return 0;
}
static int vo_tcp_register(Vo4ReadyInterest *watch) {
    long mask = watch->kind == VO_TCP_CONNECT ? FD_CONNECT : watch->kind == VO_TCP_ACCEPT ? FD_ACCEPT :
                watch->kind == VO_TCP_READ ? FD_READ : FD_WRITE;
    vo4_ready_lock();
    int code = vo_tcp_start_locked();
    if (!code) {
        int i = 1;
        while (i < WSA_MAXIMUM_WAIT_EVENTS && vo_tcp_ids[i]) ++i;
        if (i == WSA_MAXIMUM_WAIT_EVENTS) code = WSAENOBUFS;
        else if (WSAEventSelect(watch->fd, vo_tcp_events[i], mask | FD_CLOSE)) code = WSAGetLastError();
        else { vo_tcp_ids[i] = watch->id; watch->registered = i; }
    }
    vo4_ready_unlock();
    return code;
}
static void vo_tcp_unregister(Vo4ReadyInterest *watch) {
    int i = watch->registered;
    vo4_ready_lock();
    if (vo_tcp_ids[i] != watch->id || WSAEventSelect(watch->fd, NULL, 0) || !WSAResetEvent(vo_tcp_events[i])) abort();
    vo_tcp_ids[i] = 0;
    vo4_ready_unlock();
}
static void vo_tcp_join(void) {
    if (vo_tcp_started) {
        if (!WSASetEvent(vo_tcp_events[0]) || WaitForSingleObject(vo_tcp_thread, INFINITE) != WAIT_OBJECT_0) abort();
        vo_tcp_started = 0;
        if (!CloseHandle(vo_tcp_thread)) vo4_ready_report("VO4 TCP thread close failed (code ", GetLastError());
        vo_tcp_free_events();
    }
    int code = vo_tcp_shutdown();
    if (code) vo4_ready_report("VO4 TCP shutdown failed (code ", code);
}
#else
static int vo_tcp_queue = -1;
#ifndef __APPLE__
static int vo_tcp_stop = -1;
#endif
static void *vo_tcp_run(void *unused) {
    (void)unused;
    for (;;) {
#ifdef __APPLE__
        struct kevent event;
        int rc = kevent(vo_tcp_queue, NULL, 0, &event, 1, NULL);
#else
        struct epoll_event event;
        int rc = epoll_wait(vo_tcp_queue, &event, 1, -1);
#endif
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1) abort();
#ifdef __APPLE__
        uint64_t id = (uintptr_t)event.udata;
#else
        uint64_t id = event.data.u64;
#endif
        if (!id) break;
        vo4_ready_notify(id);
    }
    return NULL;
}
static void vo_tcp_free_queue(void) {
#ifndef __APPLE__
    int stop_fd = vo_tcp_stop; vo_tcp_stop = -1;
    if (stop_fd >= 0 && close(stop_fd)) vo4_ready_report("VO4 TCP stop close failed (code ", errno);
#endif
    int queue_fd = vo_tcp_queue; vo_tcp_queue = -1;
    if (queue_fd >= 0 && close(queue_fd)) vo4_ready_report("VO4 TCP queue close failed (code ", errno);
}
static int vo_tcp_start_locked(void) {
    if (vo_tcp_started) return 0;
    int code;
#ifdef __APPLE__
    vo_tcp_queue = kqueue();
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (vo_tcp_queue < 0 || fcntl(vo_tcp_queue, F_SETFD, FD_CLOEXEC) ||
        kevent(vo_tcp_queue, &stop, 1, NULL, 0, NULL)) code = errno;
#else
    struct epoll_event stop = {.events = EPOLLIN};
    vo_tcp_queue = epoll_create1(EPOLL_CLOEXEC);
    if (vo_tcp_queue < 0 || (vo_tcp_stop = eventfd(0, EFD_CLOEXEC)) < 0 ||
        epoll_ctl(vo_tcp_queue, EPOLL_CTL_ADD, vo_tcp_stop, &stop)) code = errno;
#endif
    else code = pthread_create(&vo_tcp_thread, NULL, vo_tcp_run, NULL);
    if (code) vo_tcp_free_queue(); else vo_tcp_started = 1;
    return code;
}
static int vo_tcp_change(Vo4ReadyInterest *watch, int add) {
    int writing = watch->kind == VO_TCP_WRITE || watch->kind == VO_TCP_CONNECT;
    int rc;
    do {
#ifdef __APPLE__
        struct kevent event;
        EV_SET(&event, watch->fd, writing ? EVFILT_WRITE : EVFILT_READ,
               add ? EV_ADD | EV_DISPATCH : EV_DELETE, 0, 0, (void *)(uintptr_t)watch->id);
        rc = kevent(vo_tcp_queue, &event, 1, NULL, 0, NULL);
#else
        struct epoll_event event = {0};
        event.events = (writing ? EPOLLOUT : EPOLLIN) | EPOLLONESHOT;
        event.data.u64 = watch->id;
        rc = epoll_ctl(vo_tcp_queue, add ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, watch->fd, &event);
#endif
    } while (rc < 0 && errno == EINTR);
    return rc < 0 ? errno : 0;
}
static int vo_tcp_register(Vo4ReadyInterest *watch) {
    vo4_ready_lock();
    int code = vo_tcp_start_locked();
    vo4_ready_unlock();
    if (!code) code = vo_tcp_change(watch, 1);
    watch->registered = !code;
    return code;
}
static void vo_tcp_unregister(Vo4ReadyInterest *watch) {
    if (vo_tcp_change(watch, 0)) abort();
}
static void vo_tcp_join(void) {
    if (!vo_tcp_started) return;
#ifdef __APPLE__
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    if (kevent(vo_tcp_queue, &stop, 1, NULL, 0, NULL)) abort();
#else
    if (eventfd_write(vo_tcp_stop, 1)) abort();
#endif
    if (pthread_join(vo_tcp_thread, NULL)) abort();
    vo_tcp_started = 0;
    vo_tcp_free_queue();
}
#endif

static void vo_tcp_drain(void) {
    vo_tcp_join();
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_tcp_live) abort();
#endif
}


static VoTcpResult voNetRelease(uintptr_t handle) {
    return vo_tcp_close_fd((VoTcpFd)handle);
}
// vo4:auto
static VoTcpResult voNetPort(Vo4ReadyCall *call) {
    VoTcpFd fd = (VoTcpFd)call->handle;
    return vo_tcp_port(&fd);
}
// vo4:end
static VoTcpResult voNetStartup(void) {
#ifdef _WIN32
    vo4_ready_lock();
    int code = vo_tcp_start();
    vo4_ready_unlock();
    if (code) return vo_tcp_error("startup", code);
#endif
    return (VoTcpResult){0};
}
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
// vo4:auto
static VoTcpResult voNetAccept(Vo4ReadyCall *call) {
    if (call->handle == UINTPTR_MAX) return vo_tcp_error("accept", VO_TCP_CLOSED);
    VoTcpFd fd = VO_TCP_INVALID;
    VoTcpResult result = vo_tcp_take(&fd, (VoTcpFd)call->handle);
    call->created = (uintptr_t)fd;
    if (!result.operation && result.value) result.interest = VO_TCP_ACCEPT;
    return result;
}
// vo4:end
// vo4:auto
static VoTcpResult voNetTransfer(Vo4ReadyCall *call, int writing) {
    const char *operation = writing ? "write" : "read";
    if (call->handle == UINTPTR_MAX) return vo_tcp_error(operation, VO_TCP_CLOSED);
    int limit = writing ? INT_MAX : 65536;
    int count = call->size > (size_t)limit ? limit : (int)call->size;
    VoTcpFd fd = (VoTcpFd)call->handle;
    for (;;) {
#ifdef _WIN32
        int n = writing ? send(fd, (const char *)call->input, count, 0) :
                          recv(fd, (char *)call->output, count, 0);
#else
        int n = (int)(writing ? send(fd, call->input, count, MSG_NOSIGNAL) :
                                recv(fd, call->output, count, 0));
#endif
        if (n >= 0) {
            if (writing && !n) return vo_tcp_error(operation, VO_TCP_CLOSED);
            return (VoTcpResult){.value = n, .again = writing};
        }
        int code = VO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!VO_TCP_RETRY(code)) return vo_tcp_error(operation, code);
        return (VoTcpResult){.interest = writing ? VO_TCP_WRITE : VO_TCP_READ};
    }
}
// vo4:end
// vo4:auto
static VoTcpResult voNetRead(Vo4ReadyCall *call) { return voNetTransfer(call, 0); }
// vo4:end
// vo4:auto
static VoTcpResult voNetWrite(Vo4ReadyCall *call) { return voNetTransfer(call, 1); }
// vo4:end
static const Vo4ReadyProvider voNet = {
    UINTPTR_MAX, VO_TCP_CLOSED, VO_TCP_BUSY, VO_TCP_ARGUMENT, VO_TCP_TIMEOUT,
    "VO4 TCP close failed (code ", voNetRelease, vo_tcp_register, vo_tcp_unregister, vo_tcp_drain
};
#endif
