/* Only an integer ticket leaves this thread. Do not consult even the
   runtime pointer until the current thread's active ticket matches. */
typedef struct MeoReplyCall MeoReplyCall;
typedef void (*MeoReplyDispatch)(MeoReplyCall *, const void *, void *);

typedef struct MeoReplyEdit {
    struct MeoReplyEdit *next;
    MeoWeakControl *target;
    size_t offset, width;
    void *copy;
} MeoReplyEdit;

struct MeoReplyCall {
    MeoReplyEdit *edits;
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

/* Stack-only descriptor. The provider owns the bytes through dispatch. */
typedef struct {
    const uint8_t *bytes;
    uint64_t length, ticket;
} MeoReplyBytes;

static int64_t meo_reply_byte(const MeoReplyBytes *view, int64_t index) {
    if (!meo_reply_current || !meo_reply_current->inside ||
        view->ticket != meo_reply_current->ticket || (uint64_t)index >= view->length) {
        /* Never access foreign storage on failure. The stop flag discards
           all scratch output and staged edits before control returns to C. */
        if (meo_reply_current) meo_reply_current->stopped = 1;
        return 0;
    }
    return view->bytes[index];
}
/* Reserve contiguous IDs so an echoed array can be checked in linear
   time. The first ID and count stay private even when C aliases the array. */
static uint64_t meo_reply_reserve(uint64_t count) {
    uint64_t n = __atomic_load_n(&meo_reply_serial, __ATOMIC_RELAXED);
    while (count && count <= UINT64_MAX - n) {
        if (__atomic_compare_exchange_n(&meo_reply_serial, &n, n + count, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return n + 1;
    }
    return 0;
}

static uint64_t meo_reply_ticket(void) {
    return meo_reply_reserve(1);
}

/* ID values are the only array shared with native code. Each entry's
   weak slot is tracked before acquiring the next. The enclosing invocation
   outlives the owner links, including when a later registration fails. */
typedef struct {
    MeoOwner owner;
    MeoWeakControl *target;
} MeoReplyObservation;

typedef struct {
    MeoOwner ids_owner, refs_owner;
    void *ids, *refs;
    uint64_t first;
    size_t count;
} MeoReplyRegistry;

static void meo_reply_register(MeoReplyRegistry *r, MeoWeakControl *source, int embedded,
                               size_t maximum, size_t *remaining) {
    MeoEmbeddedList *list = (MeoEmbeddedList *)meo_weak_target(source);
    if (!list || !list->count) return;
    size_t n = list->count;
    if (n > maximum || n > *remaining / sizeof(uint64_t) ||
        n > SIZE_MAX / sizeof(MeoReplyObservation) || !(r->first = meo_reply_reserve(n))) {
        fputs("MEO callback ID source exceeds limits\n", stderr);
        meo_cleanup_and_exit();
    }
    *remaining -= n * sizeof(uint64_t);
    r->count = n;
    r->ids = malloc(n * sizeof(uint64_t));
    if (!r->ids) meo_weak_failure();
    meo_track_value(&r->ids_owner, &r->ids, meo_native_array_drop, NULL);
    r->refs = malloc(n * sizeof(MeoReplyObservation));
    if (!r->refs) meo_weak_failure();
    meo_track_value(&r->refs_owner, &r->refs, meo_native_array_drop, NULL);
    MeoReplyObservation *entries = r->refs;
    for (size_t i = 0; i < n; ++i) {
        ((uint64_t *)r->ids)[i] = r->first + i;
        entries[i].target = embedded ? meo_weak_from_owner(list->items[i]) :
                                       meo_weak_copy(meo_list_read_weak(list, i));
        meo_track_weak(&entries[i].owner, &entries[i].target);
    }
}

static int meo_reply_observe(MeoEmbeddedList *dst, const MeoReplyRegistry *r, uint64_t id) {
    if (id < r->first || id - r->first >= r->count) return 0;
    MeoReplyObservation *entry = (MeoReplyObservation *)r->refs + (size_t)(id - r->first);
    if (meo_weak_target(entry->target)) {
        MeoWeakControl *copy = meo_weak_copy(entry->target);
        MeoEmbedStatus status = meo_list_add_weak(dst, &copy);
        if (status != MEO_EMBED_OK) meo_weak_release(copy);
        meo_require_list(status);
    }
    return 1; /* Expired weak list elements disappear, preserving live order. */
}

/* Only verified scalar fields enter this path. A weak control and field
   offset identify aliases without caching an object address. The boundary
   owns partial edits even when allocation throws out of the method. */
static void *meo_reply_field(MeoObject *object, void *field, size_t width, int write) {
    MeoReplyCall *call = meo_reply_current;
    if (!call || !call->inside) return field;
    size_t offset = (uintptr_t)field - (uintptr_t)object;
    for (MeoReplyEdit *item = call->edits; item; item = item->next)
        if (item->offset == offset && meo_weak_target(item->target) == object) return item->copy;
    if (!write) return field;
    MeoReplyEdit *item = malloc(sizeof(*item));
    if (!item) meo_out_of_memory("MEO reply edit allocation failed\n");
    *item = (MeoReplyEdit){.next = call->edits, .offset = offset, .width = width};
    call->edits = item;
    /* The source ID or closure capture already owns this weak slot until
       after dispatch. No method can release that owner or suspend. */
    item->target = object->weak_block;
    item->copy = malloc(width);
    if (!item->copy) meo_out_of_memory("MEO reply field allocation failed\n");
    memcpy(item->copy, field, width);
    return item->copy;
}

static void meo_reply_finish_edits(MeoReplyCall *call) {
    for (MeoReplyEdit *item = call->edits; item; item = item->next)
        if (!item->copy || !meo_weak_target(item->target)) call->stopped = 1;
    while (call->edits) {
        MeoReplyEdit *item = call->edits;
        call->edits = item->next;
        if (!call->failed && !call->stopped)
            memcpy((unsigned char *)meo_weak_target(item->target) + item->offset, item->copy, item->width);
        free(item->copy);
        free(item);
    }
}

static void meo_reply_abort_edits(void *slot) {
    MeoReplyCall *call = slot;
    call->stopped = 1;
    meo_reply_finish_edits(call);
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
    meo_reply_finish_edits(call);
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

/* The entry owns both scratch arrays until the exit checkpoint.
   The provider owns all destinations. Zero capacity permits null. */
typedef struct {
    void *first, *second;
    size_t count;
} MeoReplyResult;

static int meo_reply_separate(const void *a, size_t n, const void *b, size_t m) {
    return !n || !m || (uintptr_t)a + n <= (uintptr_t)b || (uintptr_t)b + m <= (uintptr_t)a;
}

static int meo_reply_destinations(void *a, uint64_t n, size_t x, size_t ax,
                                  void *b, uint64_t m, size_t y, size_t ay, uint64_t *written) {
    return meo_reply_range(a, n, x, ax) && meo_reply_range(b, m, y, ay) &&
           meo_reply_range(written, 1, sizeof(*written), _Alignof(uint64_t)) &&
           meo_reply_separate(a, n*x, b, m*y) &&
           meo_reply_separate(a, n*x, written, sizeof(*written)) &&
           meo_reply_separate(b, m*y, written, sizeof(*written));
}

static int meo_reply_stage(MeoReplyResult *result, size_t count, size_t limit,
                           size_t bytes, uint64_t capacity, size_t x, size_t y) {
    if (count > limit || count > capacity || count > bytes / (x+y)) return 0;
    result->count = count;
    if (!count) return 1;
    result->first = malloc(count*x);
    if (!result->first) meo_out_of_memory("MEO reply output allocation failed\n");
    if (y) {
        result->second = malloc(count*y);
        if (!result->second) {
            free(result->first);
            result->first = NULL;
            meo_out_of_memory("MEO reply value allocation failed\n");
        }
    }
    return 1;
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

static int meo_reply_elements(const void *values, uint64_t count, size_t width,
                              size_t align, size_t limit, size_t *remaining) {
    if (count > limit || count > *remaining / width ||
        !meo_reply_range(values, count, width, align)) return 0;
    *remaining -= (size_t)count * width;
    return 1;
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

/* Row lengths describe one flat array. A descriptor cannot reference
   another descriptor, create a cycle, or reuse the same input prefix. */
static int meo_reply_rows(const uint64_t *lengths, uint64_t rows, uint64_t count,
                          size_t limit, size_t *remaining) {
    if (!meo_reply_elements(lengths, rows, sizeof(*lengths), _Alignof(uint64_t), limit, remaining))
        return 0;
    for (uint64_t i = 0; i < rows; ++i) {
        if (lengths[i] > count) return 0;
        count -= lengths[i];
    }
    return !count;
}
