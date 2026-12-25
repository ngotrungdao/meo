#ifdef MEO_READINESS
static const MeoReadyProvider meoNet = {
    UINTPTR_MAX, MEO_TCP_CLOSED, MEO_TCP_BUSY, MEO_TCP_ARGUMENT, MEO_TCP_TIMEOUT,
    "MEO TCP close failed (code ", meoNetRelease, meo_tcp_register, meo_tcp_unregister, meo_tcp_drain
};
#endif
