#ifdef VO4_READINESS
static const Vo4ReadyProvider voNet = {
    UINTPTR_MAX, VO_TCP_CLOSED, VO_TCP_BUSY, VO_TCP_ARGUMENT, VO_TCP_TIMEOUT,
    "VO4 TCP close failed (code ", voNetRelease, vo_tcp_register, vo_tcp_unregister, vo_tcp_drain
};
#endif
