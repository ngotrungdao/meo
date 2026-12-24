#if defined(VO4_RETAINED_CALLBACKS) || defined(VO4_CALLBACK_PROBE)

/* Internal C ABI: data is borrowed only for the duration of post(). */
enum { VO_CALLBACK_ACCEPTED, VO_CALLBACK_FULL, VO_CALLBACK_CLOSED, VO_CALLBACK_INVALID };
#ifdef VO4_CALLBACK_PROBE
enum { VO_CALLBACK_BYTES = 256 };
typedef int (*VoCallbackPost)(void *, const unsigned char *, size_t);
static void vo_probe_callback_enter(const unsigned char *data);
#else
enum { VO_CALLBACK_BYTES = sizeof(int64_t) };
#endif
enum { VO_CALLBACK_SLOTS = 4 };
typedef void (*VoCallbackDone)(void *);
#ifdef VO4_CALLBACK_PROBE
typedef int (*VoCallbackStart)(void *, VoCallbackPost, void *, VoCallbackDone);
#endif
typedef void (*VoCallbackStop)(void *);

typedef struct {
    size_t length;
    unsigned char bytes[VO_CALLBACK_BYTES];
} VoCallbackMessage;

typedef struct {
    VoIoBudget *budget;
    VoCallbackMessage messages[VO_CALLBACK_SLOTS];
    unsigned head, count;
    uint64_t waiter;
    int closed;
    void *provider;
    VoCallbackStop stop;
} VoCallbackRegistration;

static void vo_callback_drain(void *context);
static VoIoBackend vo_callback_backend = {
    .name = "callback", .mode = VO_IO_READINESS, .limit = VO4_IO_REQUESTS,
    .local_ack = 1, .prepaid = 1, .drain = vo_callback_drain
};
static size_t vo_callback_live;
/* One slot covers the registration and its sole consumer's waiter. */
#define VO_CALLBACK_CHARGE sizeof(((VoCallbackRegistration *)0)->messages)

static void vo_callback_reject(VoCallbackRegistration *registration) {
    vo_heap_free(registration);
    vo_io_refund(1, VO_CALLBACK_CHARGE);
}

static int vo_callback_post(void *context, const unsigned char *data, size_t length) {
    VoCallbackRegistration *registration = context;
    if (length > VO_CALLBACK_BYTES || (length && !data)) return VO_CALLBACK_INVALID;
#ifdef VO4_CALLBACK_PROBE
    vo_probe_callback_enter(data);
#endif
    vo_lock();
    if (registration->closed || __atomic_load_n(&vo_shutdown_requested, __ATOMIC_ACQUIRE)) {
        vo_unlock();
        return VO_CALLBACK_CLOSED;
    }
    if (registration->count == VO_CALLBACK_SLOTS) {
        vo_unlock();
        return VO_CALLBACK_FULL;
    }
    unsigned tail = (registration->head + registration->count) % VO_CALLBACK_SLOTS;
    VoCallbackMessage *message = &registration->messages[tail];
    if (!vo_io_copy(message->bytes, sizeof(message->bytes), data, length)) abort();
    message->length = length;
    ++registration->count;
    uint64_t id = registration->waiter;
    vo_unlock();
    /* Cancellation may already have retired the ID. Never retain a task. */
    if (id) vo_io_complete(&vo_callback_backend, id, 0, 0);
    return VO_CALLBACK_ACCEPTED;
}

/* The provider calls this exactly once after stop, after every admitted
   invocation has returned and no future invocation can start. */
static void vo_callback_done(void *context) {
    VoCallbackRegistration *registration = context;
    vo_lock();
    if (!registration->closed || registration->waiter || !vo_callback_live) abort();
    VoIoBudget *budget = registration->budget;
    vo_heap_free(registration);
    vo_io_refund_locked(budget, 1, VO_CALLBACK_CHARGE);
    --vo_callback_live;
    vo_signal();
    vo_unlock();
}

static void vo_callback_close(void *context) {
    VoCallbackRegistration *registration = context;
    vo_lock();
    registration->closed = 1;
    registration->count = 0;
    uint64_t id = registration->waiter;
    registration->waiter = 0;
    vo_unlock();
    vo_io_abandon(id);
    /* Nonblocking request, outside the lock. May acknowledge inline. */
    registration->stop(registration->provider);
}

static VoCallbackRegistration *vo_callback_allocate(VoCallbackStop stop) {
    vo_co_checkpoint();
    VoCallbackRegistration *registration = vo_io_stage(&vo_io_heap, 1,
        sizeof(*registration) - VO_CALLBACK_CHARGE, VO_CALLBACK_CHARGE, "VO4 callback allocation failed\n");
    if (!registration) return NULL;
    registration->budget = vo_isolate->io_budget;
    registration->stop = stop;
    return registration;
}

static void vo_callback_publish(VoCallbackRegistration *registration, void *provider) {
    registration->provider = provider;
    vo_lock();
    ++vo_callback_live;
    vo_unlock();
}

#ifdef VO4_CALLBACK_PROBE
static VoCallbackRegistration *vo_callback_open(VoOwner *guard, void *provider,
                                                 VoCallbackStart start, VoCallbackStop stop) {
    VoCallbackRegistration *registration = vo_callback_allocate(stop);
    /* Failed start must return quiescent, with no retained user data. */
    if (!registration) return NULL;
    if (!start(provider, vo_callback_post, registration, vo_callback_done)) {
        vo_callback_reject(registration);
        return NULL;
    }
    vo_callback_publish(registration, provider);
    vo_track_value(guard, registration, vo_callback_close, NULL);
    return registration;
}
#endif

/* Sole consumer: the task holding the registration guard. */
static void vo_callback_next(VoCallbackRegistration *registration, VoCallbackMessage *out) {
    vo_task_prepare_wait();
    vo_lock();
    if (!registration->count) {
        vo_unlock();
        uint64_t id = vo_io_start(&vo_callback_backend, 0, NULL);
        if (!id) vo_co_unwind(VO_CO_CANCELLED);
        vo_lock();
        int park = !registration->count;
        registration->waiter = id;
        vo_unlock();
        if (park) vo_io_wait_ready(id, UINT64_MAX);
        vo_lock();
        registration->waiter = 0;
        vo_unlock();
        vo_io_abandon(id);
        vo_lock();
    }
    if (vo_isolate_stopping() || vo_current->co.cancel_requested) {
        vo_unlock();
        vo_co_unwind(VO_CO_CANCELLED);
    }
    if (!registration->count || registration->closed) abort();
    *out = registration->messages[registration->head];
    registration->head = (registration->head + 1) % VO_CALLBACK_SLOTS;
    --registration->count;
    vo_unlock();
}

#ifdef VO4_RETAINED_CALLBACKS
typedef int (*VoCallbackInt64)(void *, int64_t);
typedef void *(*VoCallbackSubscribe)(VoCallbackInt64, void *, VoCallbackDone);
typedef struct {
    VoObject header;
    VoCallbackRegistration *registration;
    void (*handler)(int64_t);
} VoNativeCallback;

static int vo_callback_post_int64(void *context, int64_t value) {
    return vo_callback_post(context, (const unsigned char *)&value, sizeof(value));
}

static void vo_callback_stop(VoNativeCallback *owner) {
    VoCallbackRegistration *registration = owner->registration;
    owner->registration = NULL;
    if (registration) vo_callback_close(registration);
}

static void vo_native_callback_release(VoObject *object) {
    vo_callback_stop((VoNativeCallback *)object);
}

static const VoTypeInfo vo_native_callback_type = {sizeof(VoNativeCallback), vo_native_callback_release};

static VoNativeCallback *vo_callback_new(VoOwner *guard, VoCallbackSubscribe start,
                                         VoCallbackStop stop, void (*handler)(int64_t)) {
    VoNativeCallback *owner = vo_new_owner(guard, &vo_native_callback_type);
    VoCallbackRegistration *registration = vo_callback_allocate(stop);
    if (!registration) return owner;
    void *provider = start(vo_callback_post_int64, registration, vo_callback_done);
    if (!provider) {
        vo_callback_reject(registration);
        return owner;
    }
    vo_callback_publish(registration, provider);
    owner->registration = registration;
    owner->handler = handler;
    return owner;
}

static int vo_callback_is_open(VoNativeCallback *owner) {
    return owner->registration != NULL;
}

static int vo_callback_dispatch(VoNativeCallback *owner) {
    if (!owner->registration) return 0;
    VoCallbackMessage message;
    vo_callback_next(owner->registration, &message);
    int64_t value;
    if (message.length != sizeof(value)) abort();
    memcpy(&value, message.bytes, sizeof(value));
    owner->handler(value);
    return 1;
}
#endif

static void vo_callback_drain(void *context) {
    (void)context;
    uint64_t deadline = vo_deadline_after(VO4_SHUTDOWN_WARNING_MS);
    vo_lock();
    while (vo_callback_live && vo_millis() < deadline) vo_io_sleep_locked(deadline);
    size_t pending = vo_callback_live;
    vo_unlock();
    if (!pending) return;

    /* No waiter need remain. The provider still owns final access to
       each closed registration, including its prepaid queue. */
    fprintf(stderr, "VO4 still waiting for native callback unregistration"
            " (pending: %zu, retained queue bytes: %zu)\n", pending, pending * VO_CALLBACK_CHARGE);
    vo_lock();
    while (vo_callback_live) vo_wait();
    vo_unlock();
}

#endif
