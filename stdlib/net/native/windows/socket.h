#ifdef MEO_READINESS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET MeoTcpFd;
typedef int MeoTcpSize;
#define MEO_TCP_INVALID INVALID_SOCKET
#define MEO_TCP_ERROR() WSAGetLastError()
#define MEO_TCP_BUSY WSAENOBUFS
#define MEO_TCP_ARGUMENT WSAEINVAL
#define MEO_TCP_TIMEOUT WSAETIMEDOUT
#define MEO_TCP_CLOSED WSAENOTSOCK
#define MEO_TCP_RETRY(e) ((e) == WSAEWOULDBLOCK)
static int meo_tcp_winsock;
static int meo_tcp_start(void) {
    if (meo_tcp_winsock) return 0;
    WSADATA info;
    int code = WSAStartup(MAKEWORD(2, 2), &info);
    if (!code) meo_tcp_winsock = 1;
    return code;
}
static int meo_tcp_shutdown(void) {
    int active = meo_tcp_winsock;
    meo_tcp_winsock = 0;
    return active && WSACleanup() ? WSAGetLastError() : 0;
}
#define MEO_TCP_SOCKET(family) WSASocketW(family, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT)
#define MEO_TCP_TAKE(fd) accept(fd, NULL, NULL)
#endif
