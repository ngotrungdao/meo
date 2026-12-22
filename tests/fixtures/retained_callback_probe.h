typedef struct {
    VoThread thread;
    VoCallbackPost post;
    VoCallbackDone done;
    void *context;
    unsigned char byte;
    int started, entered, stopping, drained;
} ProbeProvider;

static ProbeProvider providers[3];
static int send_enabled;
/* The owner and its child run on the same isolate. A failed registration
   leaves no provider to signal readiness. Observe the task error instead. */
static int registration_failed[3];
void vo_probe_callback_failed(int64_t mode) {
    registration_failed[mode] = 1;
}

void vo_probe_callback_send(void) {
    if (registration_failed[0]) return;
    vo_lock();
    if (providers[0].stopping || !providers[0].started) abort();
    VoCallbackRegistration *registration = providers[0].context;
    VoIoOperation *op = *vo_io_find_locked(registration->waiter);
    if (!op || op->notify != vo_isolate) abort();
    send_enabled = 1;
    vo_signal();
    vo_unlock();
}

/* Hold a real adapter frame open across owner destruction. */
static void vo_probe_callback_enter(const unsigned char *data) {
    for (int i = 1; i <= 2; ++i) {
        ProbeProvider *provider = &providers[i];
        if (data != &provider->byte) continue;
        vo_lock();
        provider->entered = 1;
        vo_signal();
        while (!provider->stopping || (i == 2 && !vo_closing)) vo_wait();
        vo_unlock();
    }
}

#ifdef _WIN32
static DWORD WINAPI probe_callback_thread(void *argument) {
#else
static void *probe_callback_thread(void *argument) {
#endif
    ProbeProvider *provider = argument;
    if (provider == providers) {
        vo_lock();
        while (!send_enabled && !provider->stopping) vo_wait();
        int send = !provider->stopping;
        vo_unlock();
        if (send) {
            unsigned char bytes[] = {5, 0, 6};
            int status = provider->post(provider->context, bytes, sizeof(bytes));
            if (status != VO_CALLBACK_ACCEPTED && status != VO_CALLBACK_CLOSED) abort();
            memset(bytes, 0, sizeof(bytes));
        }
        vo_lock();
        while (!provider->stopping) vo_wait();
        vo_unlock();
    } else {
        if (provider->post(provider->context, &provider->byte, 1) != VO_CALLBACK_CLOSED) abort();
    }
    if (provider == &providers[2] && getenv("VO4_PROBE_DELAY_CALLBACK")) {
        vo_lock();
        uint64_t end = vo_deadline_after(3 * VO4_SHUTDOWN_WARNING_MS);
        while (vo_millis() < end) vo_io_sleep_locked(end);
        VoCallbackRegistration *r = provider->context;
        if (!r->closed || r->waiter || !vo_callback_live || !vo_io_requests ||
            vo_io_buffer_bytes < VO_CALLBACK_CHARGE ||
            (r->budget && (!r->budget->detached || !r->budget->slots ||
                           r->budget->bytes < VO_CALLBACK_CHARGE))) abort();
        vo_unlock();
    }
    provider->done(provider->context);
    provider->drained = 1;
    return 0;
}

static void probe_stop(void *argument) {
    ProbeProvider *provider = argument;
    vo_lock();
    if (provider->stopping) abort();
    provider->stopping = 1;
    vo_signal();
    vo_unlock();
}

static int probe_start(void *argument, VoCallbackPost post, void *context, VoCallbackDone done) {
    ProbeProvider *provider = argument;
    provider->post = post;
    provider->context = context;
    provider->done = done;
#ifdef _WIN32
    provider->thread = CreateThread(NULL, 0, probe_callback_thread, provider, 0, NULL);
    if (!provider->thread) return 0;
#else
    if (pthread_create(&provider->thread, NULL, probe_callback_thread, provider)) return 0;
#endif
    provider->started = 1;
    return 1;
}

static int probe_burst(void *argument, VoCallbackPost post, void *context, VoCallbackDone done) {
    unsigned char byte;
    if (post(context, NULL, 1) != VO_CALLBACK_INVALID ||
        post(context, &byte, VO_CALLBACK_BYTES + 1) != VO_CALLBACK_INVALID) abort();
    for (byte = 1; byte <= 4; ++byte)
        if (post(context, &byte, 1) != VO_CALLBACK_ACCEPTED) abort();
    if (post(context, &byte, 1) != VO_CALLBACK_FULL) abort();
    if (!argument) return 0;
    ProbeProvider *provider = argument;
    provider->context = context;
    provider->done = done;
    return 1;
}

static void probe_inline_stop(void *argument) {
    ProbeProvider *provider = argument;
    VoCallbackRegistration *registration = provider->context;
    if (registration->count || !registration->closed) abort();
    provider->done(registration);
}

static VoCallbackRegistration *probe_open(VoOwner *guard, int mode) {
    VoCallbackRegistration *registration = vo_callback_open(guard, &providers[mode], probe_start, probe_stop);
    if (!registration) {
        fputs("VO4 callback provider startup failed\n", stderr);
        vo_cleanup_and_exit();
    }
    return registration;
}

int64_t vo_probe_callback_receive(void) {
    VoOwner guard;
    VoCallbackMessage message;
    ProbeProvider local = {0};
    if (vo_callback_open(&guard, NULL, probe_burst, probe_inline_stop)) abort();
    VoCallbackRegistration *registration = vo_callback_open(&guard, &local, probe_burst, probe_inline_stop);
    if (!registration) abort();
    int64_t result = 0;
    for (int i = 1; i <= 3; ++i) {
        vo_callback_next(registration, &message);
        if (message.length != 1 || message.bytes[0] != i) abort();
        result = result * 10 + message.bytes[0];
    }
    vo_release_owner();
    VoIsolate *owner = vo_isolate;
    registration = probe_open(&guard, 0);
    vo_callback_next(registration, &message);
    if (vo_isolate != owner || message.length != 3 || memcmp(message.bytes, "\005\000\006", 3)) abort();
    vo_release_owner();
    return result * 100 + message.bytes[0] * 10 + message.bytes[2];
}

void vo_probe_callback_park(int64_t mode) {
    VoOwner guard;
    VoCallbackMessage message;
    VoCallbackRegistration *registration = probe_open(&guard, (int)mode);
    vo_callback_next(registration, &message);
    abort();
}

int64_t vo_probe_callback_ready(int64_t mode) {
    for (;;) {
        if (registration_failed[mode]) return 0;
        vo_lock();
        int entered = providers[mode].entered;
        vo_unlock();
        if (entered) return 1;
        vo_io_wait_ready(0, vo_millis() + 1);
    }
}

static void vo_probe_callback_join(int status) {
    for (int i = 0; i < 3; ++i) {
        ProbeProvider *provider = &providers[i];
        if (!provider->started) {
            if (!status) abort();
            continue;
        }
#ifdef _WIN32
        if (WaitForSingleObject(provider->thread, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(provider->thread))
            abort();
#else
        if (pthread_join(provider->thread, NULL)) abort();
#endif
        if (!provider->drained || !provider->stopping) abort();
    }
    if (vo_callback_live || vo_io_pending || vo_io_heap.bytes) abort();
    if (!status) puts("native drained");
}
