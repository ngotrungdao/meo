#ifdef MEO_READINESS
// meo:auto
static MeoTcpResult meoNetTransfer(MeoReadyCall *call, int writing) {
    const char *operation = writing ? "write" : "read";
    if (call->handle == UINTPTR_MAX) return meo_tcp_error(operation, MEO_TCP_CLOSED);
    int limit = writing ? INT_MAX : 65536;
    int count = call->size > (size_t)limit ? limit : (int)call->size;
    MeoTcpFd fd = (MeoTcpFd)call->handle;
    for (;;) {
#ifdef _WIN32
        int n = writing ? send(fd, (const char *)call->input, count, 0) :
                          recv(fd, (char *)call->output, count, 0);
#else
        int n = (int)(writing ? send(fd, call->input, count, MSG_NOSIGNAL) :
                                recv(fd, call->output, count, 0));
#endif
        if (n >= 0) {
            if (writing && !n) return meo_tcp_error(operation, MEO_TCP_CLOSED);
            return (MeoTcpResult){.value = n, .again = writing};
        }
        int code = MEO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!MEO_TCP_RETRY(code)) return meo_tcp_error(operation, code);
        return (MeoTcpResult){.interest = writing ? MEO_TCP_WRITE : MEO_TCP_READ};
    }
}
// meo:end
// meo:auto
static MeoTcpResult meoNetRead(MeoReadyCall *call) { return meoNetTransfer(call, 0); }
// meo:end
// meo:auto
static MeoTcpResult meoNetWrite(MeoReadyCall *call) { return meoNetTransfer(call, 1); }
// meo:end
#endif
