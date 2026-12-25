#ifdef MEO_READINESS
// meo:auto
static MeoTcpResult meo_tcp_take(MeoTcpFd *out, MeoTcpFd listener) {
    for (;;) {
        *out = MEO_TCP_TAKE(listener);
        if (*out != MEO_TCP_INVALID) return meo_tcp_setup(out);
        int code = MEO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!MEO_TCP_RETRY(code)) return meo_tcp_error("accept", code);
        return (MeoTcpResult){.value = 1};
    }
}
// meo:end
// meo:auto
static MeoTcpResult meoNetAccept(MeoReadyCall *call) {
    if (call->handle == UINTPTR_MAX) return meo_tcp_error("accept", MEO_TCP_CLOSED);
    MeoTcpFd fd = MEO_TCP_INVALID;
    MeoTcpResult result = meo_tcp_take(&fd, (MeoTcpFd)call->handle);
    call->created = (uintptr_t)fd;
    if (!result.operation && result.value) result.interest = MEO_TCP_ACCEPT;
    return result;
}
// meo:end
#endif
