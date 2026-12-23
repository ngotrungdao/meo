#ifdef VO4_READINESS
#include <sys/epoll.h>
#include <sys/eventfd.h>
#define VO_TCP_SOCKET(family) socket(family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_TCP)
#define VO_TCP_TAKE(fd) accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK)
#endif
