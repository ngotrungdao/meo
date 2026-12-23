#ifdef VO4_READINESS
/* Nonblocking socket adapter. The caller owns every published descriptor,
   including a descriptor returned alongside a setup failure. No pointer escapes. */
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
typedef Vo4ReadyResult VoTcpResult;
enum { VO_TCP_CONNECT = 1, VO_TCP_ACCEPT, VO_TCP_READ, VO_TCP_WRITE };
#ifdef VO4_RUNTIME_VALIDATE
static size_t vo_tcp_live;
#endif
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
