/* Only an integer ticket leaves this thread. Do not consult even the
   runtime pointer until the current thread's active ticket matches. */
typedef struct MeoReplyCall MeoReplyCall;
typedef void (*MeoReplyDispatch)(MeoReplyCall *, const void *, void *);

struct MeoReplyCall {
    uint64_t ticket;
    MeoReplyDispatch dispatch;
    MeoRuntimeState *runtime;
    MeoOwner *owners;
    MeoExceptionFrame *frames;
#ifdef MEO_INTERNAL_COROUTINE_STATE
    MeoCoroutineState *task;
#endif
    int inside, failed, stopped;
};

/* MEO_RUNTIME_THREAD_LOCAL can be empty in single-isolate applications.
   The C provider can still create a thread. */
static __thread MeoReplyCall *meo_reply_current;
static uint64_t meo_reply_serial;
static uint64_t meo_reply_ticket(void) {
    uint64_t n = __atomic_load_n(&meo_reply_serial, __ATOMIC_RELAXED);
    while (n != UINT64_MAX) {
        if (__atomic_compare_exchange_n(&meo_reply_serial, &n, n + 1, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return n + 1;
    }
    return 0;
}

/* A callback of another shape must never reinterpret the typed handler
   or its argument slots, even if the two C representations coincide. */
static int meo_reply_execute(uint64_t ticket, MeoReplyDispatch dispatch,
                             const void *input, void *scratch) {
    MeoReplyCall *call = meo_reply_current;
    if (!call || call->ticket != ticket || call->stopped || call->failed) return 1;
    if (!scratch || call->dispatch != dispatch || call->inside || call->runtime != meo_active_runtime ||
#ifdef MEO_INTERNAL_COROUTINE_STATE
        call->task != meo_active_runtime->running_coroutine ||
#endif
        meo_owners != call->owners || meo_exception_frames != call->frames ||
        meo_pending_exception || meo_finally_depth || meo_control_unwinding() ||
        meo_static_cleanup_done || meo_invalidating_subtree || meo_pending_expirations) {
        call->stopped = 1;
        return 1;
    }
    call->inside = 1;
    MeoExceptionFrame boundary;
    meo_exception_frame_push(&boundary, meo_owners);
    if (setjmp(boundary.target) == 0) {
#ifdef MEO_TASKS
        /* A generated function prologue can poll even in a leaf. The same
           owner stack as an atomic block restores depth on every unwind. */
        MeoOwner guard;
        meo_atomic_enter(&guard);
        meo_co_checkpoint();
#endif
        dispatch(call, input, scratch);
#ifdef MEO_TASKS
        meo_co_checkpoint();
        meo_cleanup_to(call->owners);
#endif
    } else {
        /* Keep the original pending exception or coroutine outcome. No
           further handler entry or allocation is needed for propagation. */
        call->failed = 1;
    }
    meo_exception_frame_pop(&boundary);
    call->inside = 0;
    return call->failed || call->stopped;
}

static void meo_reply_open(MeoReplyCall *call, MeoReplyDispatch dispatch) {
    if (meo_reply_current || meo_control_unwinding() || meo_pending_exception ||
#ifdef MEO_INTERNAL_COROUTINE_STATE
        !meo_active_runtime->running_coroutine ||
#endif
        meo_invalidating_subtree || meo_pending_expirations ||
        meo_finally_depth || meo_static_cleanup_done || !(call->ticket = meo_reply_ticket())) {
        fputs("MEO invalid synchronous reply scope\n", stderr);
        meo_cleanup_and_exit();
    }
    call->dispatch = dispatch;
    call->runtime = meo_active_runtime;
    call->owners = meo_owners;
    call->frames = meo_exception_frames;
#ifdef MEO_INTERNAL_COROUTINE_STATE
    call->task = meo_active_runtime->running_coroutine;
#endif
    meo_reply_current = call;
}

static void meo_reply_close(MeoReplyCall *call) {
    meo_reply_current = NULL;
    if (call->failed) meo_exception_forward();
}

/* External ranges are a provider promise. Reject invalid shapes and
   overflowing address arithmetic before the first read. */
static int meo_reply_range(const void *p, uint64_t count, size_t width, size_t align) {
    return !count || (p && (uintptr_t)p % align == 0 &&
                       count <= (UINTPTR_MAX - (uintptr_t)p) / width);
}

static int meo_reply_text_output(uint8_t *bytes, uint64_t capacity, uint64_t *written) {
    if (!meo_reply_range(bytes, capacity, 1, 1) ||
        !meo_reply_range(written, 1, sizeof(*written), _Alignof(uint64_t))) return 0;
    return !capacity || (uintptr_t)bytes + capacity <= (uintptr_t)written ||
           (uintptr_t)written + sizeof(*written) <= (uintptr_t)bytes;
}

static int meo_reply_text_input(const uint8_t *bytes, uint64_t count, size_t *remaining) {
    if (count > *remaining || !meo_reply_range(bytes, count, 1, 1)) return 0;
    size_t bad = 0;
    *remaining -= (size_t)count;
    return meo_string_valid_utf8(meo_string_view((const char *)bytes, (size_t)count), &bad);
}

static int meo_reply_elements(const int64_t *values, uint64_t count) {
    return count <= 1024 && meo_reply_range(values, count, sizeof(*values), _Alignof(int64_t));
}

/* Generate one small typed bridge per reachable pair. The first member
   gives the common guard access to the call without erasing any function
   pointer type. The provider sees only its own exact C signature.
   Validate native input inside the unwind boundary and the provider's
   result after expiry. Commit the output only after the exit checkpoint. */
#define MEO_REPLY_VALUE(v) (v)
#define MEO_DEFINE_REPLY(S, MI, MO, CI, CO, READ, FINISH)                          \
    typedef struct { MeoReplyCall base; MO (*handler)(MI); } MeoReplyScope##S;    \
    static void meo_reply_dispatch##S(MeoReplyCall *call, const void *input,       \
                                       void *scratch) {                             \
        MeoReplyScope##S *scope = (MeoReplyScope##S *)call;                        \
        MI value = READ(*(const CI *)input);                                       \
        *(CO *)scratch = FINISH(scope->handler(value));                            \
    }                                                                              \
    static int meo_reply_enter##S(uint64_t ticket, CI input, CO *out) {             \
        CO scratch;                                                                \
        if (meo_reply_execute(ticket, meo_reply_dispatch##S, &input,               \
                              out ? &scratch : NULL)) return 1;                    \
        *out = scratch;                                                            \
        return 0;                                                                  \
    }                                                                              \
    static MO meo_reply_invoke##S(MI seed, MO (*handler)(MI),                      \
            CO (*provider)(CI, int (*)(uint64_t, CI, CO *), uint64_t)) {           \
        MeoReplyScope##S scope = {.handler = handler};                             \
        meo_reply_open(&scope.base, meo_reply_dispatch##S);                        \
        CO result = provider(seed, meo_reply_enter##S, scope.base.ticket);         \
        meo_reply_close(&scope.base);                                              \
        return FINISH(result);                                                     \
    }
