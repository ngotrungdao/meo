/* Single-isolate test provider. A signalled handle publishes its own ID. */
static int signal_live, signal_armed;
static unsigned signal_acquired, signal_released, signal_arms, signal_disarms;
static uint64_t signal_previous;
static int signal_failed_close;
static Vo4ReadyResult signal_release(uintptr_t handle) {
    if (!handle || signal_armed || --signal_live != 0) abort();
    ++signal_released;
    if (handle == 14 && signal_failed_close) {
        signal_failed_close = 0;
        return (Vo4ReadyResult){"close", 14};
    }
    return (Vo4ReadyResult){0};
}
static int signal_arm(Vo4ReadyInterest *watch) {
    if (!signal_live || signal_armed++) abort();
    watch->registered = 1;
    ++signal_arms;
    if (watch->fd == 12) return 12; /* Partial registration. */
    if (watch->fd == 15 && signal_previous) vo4_ready_notify(signal_previous);
    if (watch->fd == 42 || watch->fd == 16) vo4_ready_notify(watch->id);
    return 0;
}
static void signal_disarm(Vo4ReadyInterest *watch) {
    if (!watch->registered || !signal_live || --signal_armed != 0) abort();
    signal_previous = watch->id;
    ++signal_disarms;
    watch->registered = 0;
}
static void signal_drain(void) {
    if (signal_live || signal_armed || signal_acquired != signal_released ||
        signal_arms != signal_disarms) abort();
}
static const Vo4ReadyProvider signal_provider = {
    0, 1, 2, 3, 4, "signal release", signal_release, signal_arm, signal_disarm, signal_drain
};
static Vo4ReadyResult signal_create(Vo4ReadyCall *call) {
    const Vo4ReadyArgument *a = call->arguments;
    if (call->argument_count != 3 || a[0].kind != VO4_READY_INT64 ||
        a[1].kind != VO4_READY_BOOL || a[2].kind != VO4_READY_STRING ||
        a[2].value.text.length != 3 || memcmp(a[2].value.text.bytes, "abc", 3)) abort();
    if (!call->phase) {
        if (a[0].value.number == 11) return (Vo4ReadyResult){"before", 11};
        if (signal_live++ || call->created) abort();
        ++signal_acquired;
        call->created = (uintptr_t)a[0].value.number;
        if (call->created == 14) return (Vo4ReadyResult){0};
        if (call->created == 16) return (Vo4ReadyResult){.interest = 1};
        if (!a[1].value.boolean) return (Vo4ReadyResult){"partial", 5};
        return (Vo4ReadyResult){.interest = 1, .arm = 1};
    }
    if (call->created == 16 && call->phase == 2 && !signal_armed)
        return (Vo4ReadyResult){0};
    if (!signal_armed || call->created != (uintptr_t)a[0].value.number) abort();
    if (call->phase == 1) return (Vo4ReadyResult){.interest = 1};
    return (Vo4ReadyResult){0};
}
static Vo4ReadyResult signal_value(Vo4ReadyCall *call) {
    if (!signal_live || signal_armed) abort();
    if (call->handle == 14) signal_failed_close = 1;
    return (Vo4ReadyResult){.value = (int64_t)call->handle};
}
static Vo4ReadyResult signal_empty(Vo4ReadyCall *call) {
    if (call->argument_count || call->arguments || signal_live++) abort();
    ++signal_acquired;
    call->created = 9;
    return (Vo4ReadyResult){0};
}
