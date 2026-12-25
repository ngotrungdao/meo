/* Single-isolate test provider. A signalled handle publishes its own ID. */
static int signal_live, signal_armed;
static unsigned signal_acquired, signal_released, signal_arms, signal_disarms;
static uint64_t signal_previous;
static int signal_failed_close;
static MeoReadyResult signal_release(uintptr_t handle) {
    if (!handle || signal_armed || --signal_live != 0) abort();
    ++signal_released;
    if (handle == 14 && signal_failed_close) {
        signal_failed_close = 0;
        return (MeoReadyResult){"close", 14};
    }
    return (MeoReadyResult){0};
}
static int signal_arm(MeoReadyInterest *watch) {
    if (!signal_live || signal_armed++) abort();
    watch->registered = 1;
    ++signal_arms;
    if (watch->fd == 12) return 12; /* Partial registration. */
    if (watch->fd == 15 && signal_previous) meo_ready_notify(signal_previous);
    if (watch->fd == 42 || watch->fd == 16) meo_ready_notify(watch->id);
    return 0;
}
static void signal_disarm(MeoReadyInterest *watch) {
    if (!watch->registered || !signal_live || --signal_armed != 0) abort();
    signal_previous = watch->id;
    ++signal_disarms;
    watch->registered = 0;
}
static void signal_drain(void) {
    if (signal_live || signal_armed || signal_acquired != signal_released ||
        signal_arms != signal_disarms) abort();
}
static const MeoReadyProvider signal_provider = {
    0, 1, 2, 3, 4, "signal release", signal_release, signal_arm, signal_disarm, signal_drain
};
static MeoReadyResult signal_create(MeoReadyCall *call) {
    const MeoReadyArgument *a = call->arguments;
    if (call->argument_count != 3 || a[0].kind != MEO_READY_INT64 ||
        a[1].kind != MEO_READY_BOOL || a[2].kind != MEO_READY_STRING ||
        a[2].value.text.length != 3 || memcmp(a[2].value.text.bytes, "abc", 3)) abort();
    if (!call->phase) {
        if (a[0].value.number == 11) return (MeoReadyResult){"before", 11};
        if (signal_live++ || call->created) abort();
        ++signal_acquired;
        call->created = (uintptr_t)a[0].value.number;
        if (call->created == 14) return (MeoReadyResult){0};
        if (call->created == 16) return (MeoReadyResult){.interest = 1};
        if (!a[1].value.boolean) return (MeoReadyResult){"partial", 5};
        return (MeoReadyResult){.interest = 1, .arm = 1};
    }
    if (call->created == 16 && call->phase == 2 && !signal_armed)
        return (MeoReadyResult){0};
    if (!signal_armed || call->created != (uintptr_t)a[0].value.number) abort();
    if (call->phase == 1) return (MeoReadyResult){.interest = 1};
    return (MeoReadyResult){0};
}
static MeoReadyResult signal_value(MeoReadyCall *call) {
    if (!signal_live || signal_armed) abort();
    if (call->handle == 14) signal_failed_close = 1;
    return (MeoReadyResult){.value = (int64_t)call->handle};
}
static MeoReadyResult signal_empty(MeoReadyCall *call) {
    if (call->argument_count || call->arguments || signal_live++) abort();
    ++signal_acquired;
    call->created = 9;
    return (MeoReadyResult){0};
}
