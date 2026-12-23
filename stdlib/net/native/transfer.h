#ifdef VO4_READINESS
// vo4:auto
static VoTcpResult voNetTransfer(Vo4ReadyCall *call, int writing) {
    const char *operation = writing ? "write" : "read";
    if (call->handle == UINTPTR_MAX) return vo_tcp_error(operation, VO_TCP_CLOSED);
    int limit = writing ? INT_MAX : 65536;
    int count = call->size > (size_t)limit ? limit : (int)call->size;
    VoTcpFd fd = (VoTcpFd)call->handle;
    for (;;) {
#ifdef _WIN32
        int n = writing ? send(fd, (const char *)call->input, count, 0) :
                          recv(fd, (char *)call->output, count, 0);
#else
        int n = (int)(writing ? send(fd, call->input, count, MSG_NOSIGNAL) :
                                recv(fd, call->output, count, 0));
#endif
        if (n >= 0) {
            if (writing && !n) return vo_tcp_error(operation, VO_TCP_CLOSED);
            return (VoTcpResult){.value = n, .again = writing};
        }
        int code = VO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!VO_TCP_RETRY(code)) return vo_tcp_error(operation, code);
        return (VoTcpResult){.interest = writing ? VO_TCP_WRITE : VO_TCP_READ};
    }
}
// vo4:end
// vo4:auto
static VoTcpResult voNetRead(Vo4ReadyCall *call) { return voNetTransfer(call, 0); }
// vo4:end
// vo4:auto
static VoTcpResult voNetWrite(Vo4ReadyCall *call) { return voNetTransfer(call, 1); }
// vo4:end
#endif
