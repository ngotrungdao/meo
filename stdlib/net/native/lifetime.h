#ifdef VO4_READINESS
static VoTcpResult vo_tcp_close_fd(VoTcpFd fd) {
    if (fd != VO_TCP_INVALID) {
#ifdef VO4_RUNTIME_VALIDATE
        /* Count live owners. An OS close failure must never trigger a retry. */
        if (!__atomic_fetch_sub(&vo_tcp_live, 1, __ATOMIC_RELAXED)) abort();
#endif
#ifdef _WIN32
        if (closesocket(fd)) return vo_tcp_error("close", WSAGetLastError());
#else
        if (close(fd)) return vo_tcp_error("close", errno);
#endif
    }
    return (VoTcpResult){0};
}
static VoTcpResult voNetRelease(uintptr_t handle) {
    return vo_tcp_close_fd((VoTcpFd)handle);
}
static VoTcpResult voNetStartup(void) {
#ifdef _WIN32
    vo4_ready_lock();
    int code = vo_tcp_start();
    vo4_ready_unlock();
    if (code) return vo_tcp_error("startup", code);
#endif
    return (VoTcpResult){0};
}
#endif
