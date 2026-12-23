#ifdef VO4_READINESS
static VoTcpResult vo_tcp_close_fd(VoTcpFd fd) {
    if (fd != VO_TCP_INVALID) {
#ifdef VO4_RUNTIME_VALIDATE
        __atomic_fetch_add(&vo_tcp_attempts, 1, __ATOMIC_RELAXED);
#endif
#ifdef _WIN32
        int failed = closesocket(fd);
#else
        int failed = close(fd);
#endif
        int code = failed ? VO_TCP_ERROR() : 0;
#ifdef VO4_RUNTIME_VALIDATE
        /* Retire the logical owner even on error. Never retry a recycled descriptor. */
        __atomic_fetch_add(failed ? &vo_tcp_close_errors : &vo_tcp_closed, 1, __ATOMIC_RELAXED);
        if (!__atomic_fetch_sub(&vo_tcp_live, 1, __ATOMIC_RELAXED)) abort();
#endif
        if (failed) return vo_tcp_error("close", code);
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
