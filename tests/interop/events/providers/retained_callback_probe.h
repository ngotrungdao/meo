typedef struct {
    MeoThread thread;
    MeoCallbackPost post;
    MeoCallbackDone done;
    void *context;
    unsigned char byte;
    int started, entered, stopping, drained;
} ProbeProvider;

static ProbeProvider providers[3];
static int send_enabled;
/* The owner and its child run on the same isolate. A failed registration
   leaves no provider to signal readiness. Observe the task error instead. */
static int registration_failed[3];
void meo_probe_callback_failed(int64_t mode) {
    registration_failed[mode] = 1;
}

void meo_probe_callback_send(void) {
    if (registration_failed[0]) return;
    meo_lock();
    if (providers[0].stopping || !providers[0].started) abort();
    MeoCallbackRegistration *registration = providers[0].context;
    MeoIoOperation *op = *meo_io_find_locked(registration->waiter);
    if (!op || op->notify != meo_isolate) abort();
    send_enabled = 1;
    meo_signal();
    meo_unlock();
}

/* Hold a real adapter frame open across owner destruction. */
static void meo_probe_callback_enter(const unsigned char *data) {
    for (int i = 1; i <= 2; ++i) {
        ProbeProvider *provider = &providers[i];
        if (data != &provider->byte) continue;
        meo_lock();
        provider->entered = 1;
        meo_signal();
        while (!provider->stopping || (i == 2 && !meo_closing)) meo_wait();
        meo_unlock();
    }
}

#ifdef _WIN32
static DWORD WINAPI probe_callback_thread(void *argument) {
#else
static void *probe_callback_thread(void *argument) {
#endif
    ProbeProvider *provider = argument;
    if (provider == providers) {
        meo_lock();
        while (!send_enabled && !provider->stopping) meo_wait();
        int send = !provider->stopping;
        meo_unlock();
        if (send) {
            unsigned char bytes[] = {5, 0, 6};
            int status = provider->post(provider->context, bytes, sizeof(bytes));
            if (status != MEO_CALLBACK_ACCEPTED && status != MEO_CALLBACK_CLOSED) abort();
            memset(bytes, 0, sizeof(bytes));
        }
        meo_lock();
        while (!provider->stopping) meo_wait();
        meo_unlock();
    } else {
        if (provider->post(provider->context, &provider->byte, 1) != MEO_CALLBACK_CLOSED) abort();
    }
    if (provider == &providers[2] && getenv("MEO_PROBE_DELAY_CALLBACK")) {
        meo_lock();
        uint64_t end = meo_deadline_after(3 * MEO_SHUTDOWN_WARNING_MS);
        while (meo_millis() < end) meo_io_sleep_locked(end);
        MeoCallbackRegistration *r = provider->context;
        if (!r->closed || r->waiter || !meo_callback_live || !meo_io_requests ||
            meo_io_buffer_bytes < MEO_CALLBACK_CHARGE ||
            (r->budget && (!r->budget->detached || !r->budget->slots ||
                           r->budget->bytes < MEO_CALLBACK_CHARGE))) abort();
        meo_unlock();
    }
    provider->done(provider->context);
    provider->drained = 1;
    return 0;
}

static void probe_stop(void *argument) {
    ProbeProvider *provider = argument;
    meo_lock();
    if (provider->stopping) abort();
    provider->stopping = 1;
    meo_signal();
    meo_unlock();
}

static int probe_start(void *argument, MeoCallbackPost post, void *context, MeoCallbackDone done) {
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

static int probe_burst(void *argument, MeoCallbackPost post, void *context, MeoCallbackDone done) {
    unsigned char byte;
    if (post(context, NULL, 1) != MEO_CALLBACK_INVALID ||
        post(context, &byte, MEO_CALLBACK_BYTES + 1) != MEO_CALLBACK_INVALID) abort();
    for (byte = 1; byte <= 4; ++byte)
        if (post(context, &byte, 1) != MEO_CALLBACK_ACCEPTED) abort();
    if (post(context, &byte, 1) != MEO_CALLBACK_FULL) abort();
    if (!argument) return 0;
    ProbeProvider *provider = argument;
    provider->context = context;
    provider->done = done;
    return 1;
}

static void probe_inline_stop(void *argument) {
    ProbeProvider *provider = argument;
    MeoCallbackRegistration *registration = provider->context;
    if (registration->count || !registration->closed) abort();
    provider->done(registration);
}

static MeoCallbackRegistration *probe_open(MeoOwner *guard, int mode) {
    MeoCallbackRegistration *registration = meo_callback_open(guard, &providers[mode], probe_start, probe_stop);
    if (!registration) {
        fputs("MEO callback provider startup failed\n", stderr);
        meo_cleanup_and_exit();
    }
    return registration;
}

/* Only the fourth byte from the original burst remains. Wrap the queue,
   mutate the borrowed buffer and leave one pending event for close. */
static void probe_copied_events(MeoCallbackRegistration *registration) {
    unsigned char bytes[MEO_CALLBACK_BYTES];
    MeoCallbackMessage message;
    for (size_t i = 0; i < sizeof(bytes); ++i) bytes[i] = (unsigned char)i;
    if (meo_callback_post(registration, bytes, sizeof(bytes)) != MEO_CALLBACK_ACCEPTED) abort();
    memset(bytes, 0, sizeof(bytes));
    if (meo_callback_post(registration, NULL, 0) != MEO_CALLBACK_ACCEPTED ||
        meo_callback_post(registration, bytes, 1) != MEO_CALLBACK_ACCEPTED) abort();
    meo_lock();
    size_t requests = meo_io_requests, charged = meo_io_buffer_bytes;
    meo_unlock();
    if (meo_callback_post(registration, bytes, sizeof(bytes)) != MEO_CALLBACK_FULL ||
        meo_callback_post(registration, NULL, 1) != MEO_CALLBACK_INVALID ||
        meo_callback_post(registration, bytes, sizeof(bytes) + 1) != MEO_CALLBACK_INVALID) abort();
    meo_lock();
    if (registration->count != MEO_CALLBACK_SLOTS || meo_io_requests != requests ||
        meo_io_buffer_bytes != charged || !requests || charged < MEO_CALLBACK_CHARGE) abort();
    meo_unlock();
    meo_callback_next(registration, &message);
    if (message.length != 1 || message.bytes[0] != 4) abort();
    meo_callback_next(registration, &message);
    if (message.length != sizeof(bytes)) abort();
    for (size_t i = 0; i < sizeof(bytes); ++i)
        if (message.bytes[i] != (unsigned char)i) abort();
    meo_callback_next(registration, &message);
    if (message.length || registration->count != 1) abort();
}

int64_t meo_probe_callback_receive(void) {
    MeoOwner guard;
    MeoCallbackMessage message;
    ProbeProvider local = {0};
    if (meo_callback_open(&guard, NULL, probe_burst, probe_inline_stop)) abort();
    MeoCallbackRegistration *registration = meo_callback_open(&guard, &local, probe_burst, probe_inline_stop);
    if (!registration) abort();
    int64_t result = 0;
    for (int i = 1; i <= 3; ++i) {
        meo_callback_next(registration, &message);
        if (message.length != 1 || message.bytes[0] != i) abort();
        result = result * 10 + message.bytes[0];
    }
    probe_copied_events(registration);
    meo_release_owner();
    MeoIsolate *owner = meo_isolate;
    registration = probe_open(&guard, 0);
    meo_callback_next(registration, &message);
    if (meo_isolate != owner || message.length != 3 || memcmp(message.bytes, "\005\000\006", 3)) abort();
    meo_release_owner();
    return result * 100 + message.bytes[0] * 10 + message.bytes[2];
}

void meo_probe_callback_park(int64_t mode) {
    MeoOwner guard;
    MeoCallbackMessage message;
    MeoCallbackRegistration *registration = probe_open(&guard, (int)mode);
    meo_callback_next(registration, &message);
    abort();
}

int64_t meo_probe_callback_ready(int64_t mode) {
    for (;;) {
        if (registration_failed[mode]) return 0;
        meo_lock();
        int entered = providers[mode].entered;
        meo_unlock();
        if (entered) return 1;
        meo_io_wait_ready(0, meo_millis() + 1);
    }
}

static void meo_probe_callback_join(int status) {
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
    if (meo_callback_live || meo_io_pending || meo_io_heap.bytes) abort();
    if (!status) puts("native drained");
}
