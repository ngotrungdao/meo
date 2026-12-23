#ifdef VO4_READINESS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET VoTcpFd;
typedef int VoTcpSize;
#define VO_TCP_INVALID INVALID_SOCKET
#define VO_TCP_ERROR() WSAGetLastError()
#define VO_TCP_BUSY WSAENOBUFS
#define VO_TCP_ARGUMENT WSAEINVAL
#define VO_TCP_TIMEOUT WSAETIMEDOUT
#define VO_TCP_CLOSED WSAENOTSOCK
#define VO_TCP_RETRY(e) ((e) == WSAEWOULDBLOCK)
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
#define VO_TCP_SOCKET(family) WSASocketW(family, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT)
#define VO_TCP_TAKE(fd) accept(fd, NULL, NULL)
#endif
