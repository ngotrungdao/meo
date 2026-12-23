/* Single-isolate test provider. A signalled handle publishes its own ID. */
static int signal_live, signal_armed;
static Vo4ReadyResult signal_release(uintptr_t handle) {
    if (!handle || signal_armed || --signal_live != 0) abort();
    return (Vo4ReadyResult){0};
}
static int signal_arm(Vo4ReadyInterest *watch) {
    if (!signal_live || signal_armed++) abort();
    watch->registered = 1;
    if (watch->fd == 42) vo4_ready_notify(watch->id);
    return 0;
}
static void signal_disarm(Vo4ReadyInterest *watch) {
    if (!watch->registered || !signal_live || --signal_armed != 0) abort();
    watch->registered = 0;
}
static void signal_drain(void) {
    if (signal_live || signal_armed) abort();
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
        if (signal_live++ || call->created) abort();
        call->created = (uintptr_t)a[0].value.number;
        if (!a[1].value.boolean) return (Vo4ReadyResult){"partial", 5};
        return (Vo4ReadyResult){.interest = 1, .arm = 1};
    }
    if (!signal_armed || call->created != (uintptr_t)a[0].value.number) abort();
    if (call->phase == 1) return (Vo4ReadyResult){.interest = 1};
    return (Vo4ReadyResult){0};
}
static Vo4ReadyResult signal_value(Vo4ReadyCall *call) {
    if (!signal_live || signal_armed) abort();
    return (Vo4ReadyResult){.value = (int64_t)call->handle};
}
static Vo4ReadyResult signal_empty(Vo4ReadyCall *call) {
    if (call->argument_count || call->arguments || signal_live++) abort();
    call->created = 9;
    return (Vo4ReadyResult){0};
}
