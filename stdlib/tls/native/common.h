#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#ifdef MEO_TLS_AUDIT
/* Worker and scheduler threads can update these counters concurrently. */
static unsigned tlsOpened, tlsClosed, tlsStarted, tlsFinished;
static unsigned tlsProviderRefs, tlsProviderDrops;
static unsigned long long tlsBorrowed, tlsReturned;
#define TLS_CHARGE(counter, amount) ((void)__atomic_fetch_add(&(counter), (amount), __ATOMIC_RELAXED))
#define TLS_REF() TLS_CHARGE(tlsProviderRefs, 1)
#define TLS_DROP(call) do { call; TLS_CHARGE(tlsProviderDrops, 1); } while (0)
#define TLS_CHECK_DROP(ok) do { if (ok) TLS_CHARGE(tlsProviderDrops, 1); } while (0)
#else
#define TLS_CHARGE(counter, amount) ((void)0)
#define TLS_REF() ((void)0)
#define TLS_DROP(call) ((void)(call))
#define TLS_CHECK_DROP(ok) ((void)(ok))
#endif

typedef struct MeoTlsChannel MeoTlsChannel;
typedef struct {
    char host[254], ca[4096], service[6];
    int secure, action, count;
    MeoTlsChannel *channel;
} MeoTlsOwner;

static int tlsRunning(void *cancel) {
    typedef int (*Poll)(void *);
    return (*(Poll *)cancel)(cancel);
}

#ifndef __APPLE__
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET TlsSocket;
#define TLS_INVALID INVALID_SOCKET
static void tlsWindowsClose(SOCKET fd) {
    if (!closesocket(fd)) TLS_CHARGE(tlsClosed, 1);
}
#define TLS_AGAIN (WSAGetLastError() == WSAEWOULDBLOCK)
#else
#include <netdb.h>
#include <arpa/inet.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
typedef int TlsSocket;
#define TLS_INVALID (-1)
#define tlsCloseSocket close
#define TLS_AGAIN (errno == EAGAIN || errno == EINPROGRESS || errno == EINTR)
#endif

static int tlsWait(TlsSocket fd, int writeMode, void *cancel) {
    while (tlsRunning(cancel)) {
#ifdef _WIN32
        WSAPOLLFD entry = {fd, writeMode ? POLLWRNORM : POLLRDNORM, 0};
        int rc = WSAPoll(&entry, 1, 25);
#else
        struct pollfd entry = {fd, writeMode ? POLLOUT : POLLIN, 0};
        int rc = poll(&entry, 1, 25);
        if (rc < 0 && errno == EINTR) continue;
#endif
        if (rc) return rc > 0;
    }
    return 0;
}

/* On Windows an unreachable first address may take multiple SYN retries.
   Keep the first attempt alive while trying one alternate address. */
#ifdef _WIN32
static SOCKET tlsWindowsDial(struct addrinfo *it, void *cancel) {
    WSAPOLLFD pending[2] = {0};
    int count = 0;
    SOCKET winner = INVALID_SOCKET;
    ULONGLONG next = 0;
    while ((it || count) && tlsRunning(cancel)) {
        if (it && count < 2 && (!count || GetTickCount64() >= next)) {
            struct addrinfo *target = it;
            it = it->ai_next;
            SOCKET fd = WSASocketW(target->ai_family, SOCK_STREAM, IPPROTO_TCP, NULL, 0,
                                   WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
            if (fd == INVALID_SOCKET) continue;
            TLS_CHARGE(tlsOpened, 1);
            u_long on = 1;
            if (ioctlsocket(fd, FIONBIO, &on)) { tlsWindowsClose(fd); continue; }
            if (!connect(fd, target->ai_addr, (int)target->ai_addrlen)) { winner = fd; break; }
            if (!TLS_AGAIN) { tlsWindowsClose(fd); continue; }
            pending[count++] = (WSAPOLLFD){fd, POLLWRNORM, 0};
            next = GetTickCount64() + 200;
        }
        int rc = WSAPoll(pending, count, 25);
        if (rc < 0) break;
        for (int i = count - 1; i >= 0 && rc; --i) {
            if (!pending[i].revents) continue;
            SOCKET fd = pending[i].fd;
            pending[i] = pending[--count];
            int error = 0, len = sizeof error;
            if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&error, &len) && !error) {
                winner = fd;
                break;
            }
            tlsWindowsClose(fd);
        }
        if (winner != INVALID_SOCKET) break;
    }
    while (count) tlsWindowsClose(pending[--count].fd);
    return winner;
}
#endif

static TlsSocket tlsDial(const MeoTlsOwner *o, void *cancel) {
    struct addrinfo hints = {0}, *addresses = NULL;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(o->host, o->service, &hints, &addresses)) return TLS_INVALID;
#ifdef _WIN32
    TlsSocket fd = tlsWindowsDial(addresses, cancel);
#else
    TlsSocket fd = TLS_INVALID;
    for (struct addrinfo *it = addresses; it && tlsRunning(cancel); it = it->ai_next) {
        fd = socket(it->ai_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        socklen_t len = sizeof(int);
        if (fd == TLS_INVALID) continue;
        TLS_CHARGE(tlsOpened, 1);

        int error = 0;
        if ((!connect(fd, it->ai_addr, (int)it->ai_addrlen) ||
            (TLS_AGAIN && tlsWait(fd, 1, cancel) &&
             !getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&error, &len) && !error))) break;
        if (tlsCloseSocket(fd) == 0) TLS_CHARGE(tlsClosed, 1);
        fd = TLS_INVALID;
    }
#endif
    freeaddrinfo(addresses);
    return fd;
}

static int tlsPlain(TlsSocket fd, int action, uint8_t *data, int n, void *cancel) {
    if (action == 3) return shutdown(fd, 1) ? -6 : 0;
    int done = 0;
    while (done < n && tlsRunning(cancel)) {
        int k = action == 1 ? (int)recv(fd, (char *)data, n, 0)
            : (int)send(fd, (char *)data + done, n - done,
#ifdef _WIN32
                0
#else
                MSG_NOSIGNAL
#endif
            );
        if (k < 0 && TLS_AGAIN && tlsWait(fd, action == 2, cancel)) continue;
        if (k < 0) return -6;
        if (action == 1) return k;
        if (!k) return -6;
        done += k;
    }
    return done == n ? done : -6;
}
#endif
