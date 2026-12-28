#if defined(MEO_RETAINED_CALLBACKS) || defined(MEO_CALLBACK_PROBE)

/* Internal C ABI: data is borrowed only for the duration of post(). */
enum { MEO_CALLBACK_ACCEPTED, MEO_CALLBACK_FULL, MEO_CALLBACK_CLOSED, MEO_CALLBACK_INVALID };
#ifdef MEO_CALLBACK_PROBE
enum { MEO_CALLBACK_BYTES = 256 };
typedef int (*MeoCallbackPost)(void *, const unsigned char *, size_t);
static void meo_probe_callback_enter(const unsigned char *data);
#else
enum { MEO_CALLBACK_BYTES = sizeof(int64_t) };
#endif
enum { MEO_CALLBACK_SLOTS = 4 };
typedef void (*MeoCallbackDone)(void *);
#ifdef MEO_CALLBACK_PROBE
typedef int (*MeoCallbackStart)(void *, MeoCallbackPost, void *, MeoCallbackDone);
#endif
typedef void (*MeoCallbackStop)(void *);

typedef struct {
    size_t length;
    unsigned char bytes[MEO_CALLBACK_BYTES];
} MeoCallbackMessage;

typedef struct {
    MeoIoBudget *budget;
    MeoCallbackMessage messages[MEO_CALLBACK_SLOTS];
    unsigned head, count;
    uint64_t waiter;
    int closed;
    void *provider;
    MeoCallbackStop stop;
} MeoCallbackRegistration;

static void meo_callback_drain(void *context);
static MeoIoBackend meo_callback_backend = {
    .name = "callback", .mode = MEO_IO_READINESS, .limit = MEO_IO_REQUESTS,
    .local_ack = 1, .prepaid = 1, .drain = meo_callback_drain
};
static size_t meo_callback_live;
/* One slot covers the registration and its sole consumer's waiter. */
#define MEO_CALLBACK_CHARGE sizeof(((MeoCallbackRegistration *)0)->messages)

static void meo_callback_reject(MeoCallbackRegistration *registration) {
    meo_heap_free(registration);
    meo_io_refund(1, MEO_CALLBACK_CHARGE);
}

static int meo_callback_post(void *context, const unsigned char *data, size_t length) {
    MeoCallbackRegistration *registration = context;
    if (length > MEO_CALLBACK_BYTES || (length && !data)) return MEO_CALLBACK_INVALID;
#ifdef MEO_CALLBACK_PROBE
    meo_probe_callback_enter(data);
#elif defined(MEO_TEST_CALLBACK_POST)
    /* Pause an integer post without selecting the byte-payload prototype. */
    MEO_TEST_CALLBACK_POST(context);
#endif
    meo_lock();
    if (registration->closed || __atomic_load_n(&meo_shutdown_requested, __ATOMIC_ACQUIRE)) {
        meo_unlock();
        return MEO_CALLBACK_CLOSED;
    }
    if (registration->count == MEO_CALLBACK_SLOTS) {
        meo_unlock();
        return MEO_CALLBACK_FULL;
    }
    unsigned tail = (registration->head + registration->count) % MEO_CALLBACK_SLOTS;
    MeoCallbackMessage *message = &registration->messages[tail];
    if (!meo_io_copy(message->bytes, sizeof(message->bytes), data, length)) abort();
    message->length = length;
    ++registration->count;
    uint64_t id = registration->waiter;
    meo_unlock();
    /* Cancellation may already have retired the ID. Never retain a task. */
    if (id) meo_io_complete(&meo_callback_backend, id, 0, 0);
    return MEO_CALLBACK_ACCEPTED;
}

/* The provider calls this exactly once after stop, after every admitted
   invocation has returned and no future invocation can start. */
static void meo_callback_done(void *context) {
    MeoCallbackRegistration *registration = context;
    meo_lock();
    if (!registration->closed || registration->waiter || !meo_callback_live) abort();
    MeoIoBudget *budget = registration->budget;
    meo_heap_free(registration);
    meo_io_refund_locked(budget, 1, MEO_CALLBACK_CHARGE);
    --meo_callback_live;
    meo_signal();
    meo_unlock();
}

static void meo_callback_close(void *context) {
    MeoCallbackRegistration *registration = context;
    meo_lock();
    registration->closed = 1;
    registration->count = 0;
    uint64_t id = registration->waiter;
    registration->waiter = 0;
    meo_unlock();
    meo_io_abandon(id);
    /* Nonblocking request, outside the lock. May acknowledge inline. */
    registration->stop(registration->provider);
}

static MeoCallbackRegistration *meo_callback_allocate(MeoCallbackStop stop) {
    meo_co_checkpoint();
    MeoCallbackRegistration *registration = meo_io_stage(&meo_io_heap, 1,
        sizeof(*registration) - MEO_CALLBACK_CHARGE, MEO_CALLBACK_CHARGE, "MEO callback allocation failed\n");
    if (!registration) return NULL;
    registration->budget = meo_isolate->io_budget;
    registration->stop = stop;
    return registration;
}

static void meo_callback_publish(MeoCallbackRegistration *registration, void *provider) {
    registration->provider = provider;
    meo_lock();
    ++meo_callback_live;
    meo_unlock();
}

#ifdef MEO_CALLBACK_PROBE
static MeoCallbackRegistration *meo_callback_open(MeoOwner *guard, void *provider,
                                                 MeoCallbackStart start, MeoCallbackStop stop) {
    MeoCallbackRegistration *registration = meo_callback_allocate(stop);
    /* Failed start must return quiescent, with no retained user data. */
    if (!registration) return NULL;
    if (!start(provider, meo_callback_post, registration, meo_callback_done)) {
        meo_callback_reject(registration);
        return NULL;
    }
    meo_callback_publish(registration, provider);
    meo_track_value(guard, registration, meo_callback_close, NULL);
    return registration;
}
#endif

/* Sole consumer: the task holding the registration guard. */
static void meo_callback_next(MeoCallbackRegistration *registration, MeoCallbackMessage *out) {
    meo_task_prepare_wait();
    meo_lock();
    if (!registration->count) {
        meo_unlock();
        uint64_t id = meo_io_start(&meo_callback_backend, 0, NULL);
        if (!id) meo_co_unwind(MEO_CO_CANCELLED);
        meo_lock();
        int park = !registration->count;
        registration->waiter = id;
        meo_unlock();
        if (park) meo_io_wait_ready(id, UINT64_MAX);
        meo_lock();
        registration->waiter = 0;
        meo_unlock();
        meo_io_abandon(id);
        meo_lock();
    }
    if (meo_isolate_stopping() || meo_current->co.cancel_requested) {
        meo_unlock();
        meo_co_unwind(MEO_CO_CANCELLED);
    }
    if (!registration->count || registration->closed) abort();
    *out = registration->messages[registration->head];
    registration->head = (registration->head + 1) % MEO_CALLBACK_SLOTS;
    --registration->count;
    meo_unlock();
}

#ifdef MEO_RETAINED_CALLBACKS
typedef int (*MeoCallbackInt64)(void *, int64_t);
typedef void *(*MeoCallbackSubscribe)(MeoCallbackInt64, void *, MeoCallbackDone);
typedef struct {
    MeoObject header;
    MeoCallbackRegistration *registration;
    void (*handler)(int64_t);
    /* Borrowed from an enclosing strong local, never stored on the
       shared registration. Only the owner task may inspect this pair. */
    void (*invoke)(MeoWeakControl *, int64_t);
    MeoWeakControl *environment;
} MeoNativeCallback;

static int meo_callback_post_int64(void *context, int64_t value) {
    return meo_callback_post(context, (const unsigned char *)&value, sizeof(value));
}

static void meo_callback_stop(MeoNativeCallback *owner) {
    MeoCallbackRegistration *registration = owner->registration;
    owner->registration = NULL;
    owner->invoke = NULL;
    owner->environment = NULL;
    if (registration) meo_callback_close(registration);
}

static void meo_native_callback_release(MeoObject *object) {
    meo_callback_stop((MeoNativeCallback *)object);
}

static const MeoTypeInfo meo_native_callback_type = {sizeof(MeoNativeCallback), meo_native_callback_release};

static MeoNativeCallback *meo_callback_new(MeoOwner *guard, MeoCallbackSubscribe start,
                                         MeoCallbackStop stop, void (*handler)(int64_t)) {
    MeoNativeCallback *owner = meo_new_owner(guard, &meo_native_callback_type);
    MeoCallbackRegistration *registration = meo_callback_allocate(stop);
    if (!registration) return owner;
    void *provider = start(meo_callback_post_int64, registration, meo_callback_done);
    if (!provider) {
        meo_callback_reject(registration);
        return owner;
    }
    meo_callback_publish(registration, provider);
    owner->registration = registration;
    owner->handler = handler;
    return owner;
}

static int meo_callback_is_open(MeoNativeCallback *owner) {
    return owner->registration != NULL;
}

static int meo_callback_dispatch(MeoNativeCallback *owner) {
    if (!owner->registration) return 0;
    MeoCallbackMessage message;
    meo_callback_next(owner->registration, &message);
    int64_t value;
    if (message.length != sizeof(value)) abort();
    memcpy(&value, message.bytes, sizeof(value));
    if (owner->invoke) owner->invoke(owner->environment, value);
    else owner->handler(value);
    return 1;
}
#endif

static void meo_callback_drain(void *context) {
    (void)context;
    uint64_t deadline = meo_deadline_after(MEO_SHUTDOWN_WARNING_MS);
    meo_lock();
#ifdef MEO_TEST_CALLBACK_DRAIN
    MEO_TEST_CALLBACK_DRAIN();
#endif
    while (meo_callback_live && meo_millis() < deadline) meo_io_sleep_locked(deadline);
    size_t pending = meo_callback_live;
    meo_unlock();
    if (!pending) return;

    /* No waiter need remain. The provider still owns final access to
       each closed registration, including its prepaid queue. */
    fprintf(stderr, "MEO still waiting for native callback unregistration"
            " (pending: %zu, retained queue bytes: %zu)\n", pending, pending * MEO_CALLBACK_CHARGE);
    meo_lock();
    while (meo_callback_live) meo_wait();
    meo_unlock();
}

#endif
