#ifdef VO4_READINESS
#include <sys/event.h>
#define VO_TCP_SOCKET(family) socket(family, SOCK_STREAM, IPPROTO_TCP)
#define VO_TCP_TAKE(fd) accept(fd, NULL, NULL)
#endif
