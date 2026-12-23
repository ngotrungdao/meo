#ifdef VO4_READINESS
/* Nonblocking socket adapter. The caller owns every published descriptor,
   including a descriptor returned alongside a setup failure. No pointer escapes. */
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#ifdef VO4_SHUTDOWN_TRACE
#include <stdio.h>
static void vo_tcp_trace(const char *stage) {
    fprintf(stderr, "VO4 TCP reactor %s\n", stage);
    fflush(stderr);
}
#else
#define vo_tcp_trace(stage) ((void)0)
#endif
typedef Vo4ReadyResult VoTcpResult;
enum { VO_TCP_CONNECT = 1, VO_TCP_ACCEPT, VO_TCP_READ, VO_TCP_WRITE };
#ifdef VO4_RUNTIME_VALIDATE
static size_t vo_tcp_live;
static size_t vo_tcp_acquired, vo_tcp_peak, vo_tcp_attempts, vo_tcp_closed, vo_tcp_close_errors;
static size_t vo_tcp_cleanup_errors;
/* Counts describe ownership and OS outcomes separately. No allocation on cleanup. */
static void vo_tcp_acquire(void) {
    __atomic_fetch_add(&vo_tcp_acquired, 1, __ATOMIC_RELAXED);
    size_t live = __atomic_add_fetch(&vo_tcp_live, 1, __ATOMIC_RELAXED);
    size_t peak = __atomic_load_n(&vo_tcp_peak, __ATOMIC_RELAXED);
    while (live > peak && !__atomic_compare_exchange_n(&vo_tcp_peak, &peak, live, 0,
                                                       __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {}
}
#endif
static void vo_tcp_cleanup_error(const char *label, int code) {
#ifdef VO4_RUNTIME_VALIDATE
    __atomic_fetch_add(&vo_tcp_cleanup_errors, 1, __ATOMIC_RELAXED);
#endif
    vo4_ready_report(label, code);
}
static VoTcpResult vo_tcp_error(const char *operation, int code) {
    return (VoTcpResult){operation, code, 0};
}
typedef struct { const char *bytes; size_t length; } VoTcpAddress;
#ifndef _WIN32
#include <pthread.h>

#include <errno.h>
#include <unistd.h>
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
#endif
