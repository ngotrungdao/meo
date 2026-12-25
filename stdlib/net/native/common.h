#ifdef MEO_READINESS
/* Nonblocking socket adapter. The caller owns every published descriptor,
   including a descriptor returned alongside a setup failure. No pointer escapes. */
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#ifdef MEO_SHUTDOWN_TRACE
#include <stdio.h>
static void meo_tcp_trace(const char *stage) {
    fprintf(stderr, "MEO TCP reactor %s\n", stage);
    fflush(stderr);
}
#else
#define meo_tcp_trace(stage) ((void)0)
#endif
typedef MeoReadyResult MeoTcpResult;
enum { MEO_TCP_CONNECT = 1, MEO_TCP_ACCEPT, MEO_TCP_READ, MEO_TCP_WRITE };
#ifdef MEO_RUNTIME_VALIDATE
static size_t meo_tcp_live;
static size_t meo_tcp_acquired, meo_tcp_peak, meo_tcp_attempts, meo_tcp_closed, meo_tcp_close_errors;
static size_t meo_tcp_cleanup_errors;
/* Counts describe ownership and OS outcomes separately. No allocation on cleanup. */
static void meo_tcp_acquire(void) {
    __atomic_fetch_add(&meo_tcp_acquired, 1, __ATOMIC_RELAXED);
    size_t live = __atomic_add_fetch(&meo_tcp_live, 1, __ATOMIC_RELAXED);
    size_t peak = __atomic_load_n(&meo_tcp_peak, __ATOMIC_RELAXED);
    while (live > peak && !__atomic_compare_exchange_n(&meo_tcp_peak, &peak, live, 0,
                                                       __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
}
#endif
static void meo_tcp_cleanup_error(const char *label, int code) {
#ifdef MEO_RUNTIME_VALIDATE
    __atomic_fetch_add(&meo_tcp_cleanup_errors, 1, __ATOMIC_RELAXED);
#endif
    meo_ready_report(label, code);
}
static MeoTcpResult meo_tcp_error(const char *operation, int code) {
    return (MeoTcpResult){operation, code, 0};
}
typedef struct { const char *bytes; size_t length; } MeoTcpAddress;
#ifndef _WIN32
#include <pthread.h>

#include <errno.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
typedef int MeoTcpFd;
typedef socklen_t MeoTcpSize;
#define MEO_TCP_INVALID (-1)
#define MEO_TCP_ERROR() errno
#define MEO_TCP_BUSY ENOBUFS
#define MEO_TCP_ARGUMENT EINVAL
#define MEO_TCP_TIMEOUT ETIMEDOUT
#define MEO_TCP_CLOSED EBADF
#define MEO_TCP_RETRY(e) ((e) == EAGAIN || (e) == EWOULDBLOCK)
#endif
#endif
