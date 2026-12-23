#ifdef VO4_READINESS
// vo4:auto
static VoTcpResult vo_tcp_take(VoTcpFd *out, VoTcpFd listener) {
    for (;;) {
        *out = VO_TCP_TAKE(listener);
        if (*out != VO_TCP_INVALID) return vo_tcp_setup(out);
        int code = VO_TCP_ERROR();
#ifndef _WIN32
        if (code == EINTR) continue;
#endif
        if (!VO_TCP_RETRY(code)) return vo_tcp_error("accept", code);
        return (VoTcpResult){.value = 1};
    }
}
// vo4:end
// vo4:auto
static VoTcpResult voNetAccept(Vo4ReadyCall *call) {
    if (call->handle == UINTPTR_MAX) return vo_tcp_error("accept", VO_TCP_CLOSED);
    VoTcpFd fd = VO_TCP_INVALID;
    VoTcpResult result = vo_tcp_take(&fd, (VoTcpFd)call->handle);
    call->created = (uintptr_t)fd;
    if (!result.operation && result.value) result.interest = VO_TCP_ACCEPT;
    return result;
}
// vo4:end
#endif
