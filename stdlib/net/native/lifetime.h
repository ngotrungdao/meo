#ifdef MEO_READINESS
static MeoTcpResult meo_tcp_close_fd(MeoTcpFd fd) {
    if (fd != MEO_TCP_INVALID) {
#ifdef MEO_RUNTIME_VALIDATE
        __atomic_fetch_add(&meo_tcp_attempts, 1, __ATOMIC_RELAXED);
#endif
#ifdef _WIN32
        int failed = closesocket(fd);
#else
        int failed = close(fd);
#endif
        int code = failed ? MEO_TCP_ERROR() : 0;
#ifdef MEO_RUNTIME_VALIDATE
        /* Retire the logical owner even on error. Never retry a recycled descriptor. */
        __atomic_fetch_add(failed ? &meo_tcp_close_errors : &meo_tcp_closed, 1, __ATOMIC_RELAXED);
        if (!__atomic_fetch_sub(&meo_tcp_live, 1, __ATOMIC_RELAXED)) abort();
#endif
        if (failed) return meo_tcp_error("close", code);
    }
    return (MeoTcpResult){0};
}
static MeoTcpResult meoNetRelease(uintptr_t handle) {
    return meo_tcp_close_fd((MeoTcpFd)handle);
}
static MeoTcpResult meoNetStartup(void) {
#ifdef _WIN32
    meo_ready_lock();
    int code = meo_tcp_start();
    meo_ready_unlock();
    if (code) return meo_tcp_error("startup", code);
#endif
    return (MeoTcpResult){0};
}
#endif
