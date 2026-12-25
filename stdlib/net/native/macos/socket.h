#ifdef MEO_READINESS
#include <sys/event.h>
#define MEO_TCP_SOCKET(family) socket(family, SOCK_STREAM, IPPROTO_TCP)
#define MEO_TCP_TAKE(fd) accept(fd, NULL, NULL)
#endif
