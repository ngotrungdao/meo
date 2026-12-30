#include <stddef.h>
typedef struct MeoObject MeoObject;
typedef struct MeoString MeoString;
typedef struct MeoWeakControl MeoWeakControl;
typedef void (*MeoWeakReferenceVisitor)(MeoWeakControl *);
typedef struct MeoTypeInfo {
    size_t size;
    void (*release_fields)(MeoObject *);
    const struct MeoTypeInfo *base_type;
#ifdef MEO_RUNTIME_VALIDATE
    void (*visit_weak_references)(MeoObject *, MeoWeakReferenceVisitor);
#endif
} MeoTypeInfo;
typedef struct MeoWeakEntry MeoWeakEntry;
struct MeoWeakControl {
    MeoObject *object;
    uint32_t weak_count;
    MeoWeakEntry *collection_entries;
    struct MeoOwner *source_iterators;
#ifdef MEO_RUNTIME_VALIDATE
    size_t debug_reference_count;
    int debug_invalidating;
    struct MeoWeakControl *debug_previous, *debug_next, *debug_chain;
#endif
};
struct MeoObject {
    const MeoTypeInfo *type;
    MeoWeakControl *weak_block;
};

/* Ownership links live in the allocation prefix, outside the object header. */
typedef union MeoAllocation MeoAllocation;
union MeoAllocation {
    struct {
        MeoAllocation *parent, *first_child, *next, *previous;
        MeoAllocation *pending_next;
        int pending;
        #ifdef MEO_RUNTIME_VALIDATE
        MeoAllocation *debug_previous, *debug_next, *debug_chain;
        int debug_owned;
        uint64_t debug_identity;
        #endif
    } links;
    long double alignment;
    void *pointer_alignment;
};

#ifdef MEO_RUNTIME_VALIDATE
/* Scratch for a single, non-suspending validation pass. Buckets contain
   only registry members, never a candidate supplied by an ownership link.
   The chain fields are rebuilt from the live registries on every pass. */
enum { MEO_DEBUG_BUCKETS = 128 };
typedef struct MeoDebugIndex {
    MeoAllocation *allocations[MEO_DEBUG_BUCKETS];
    MeoWeakControl *controls[MEO_DEBUG_BUCKETS];
    MeoWeakEntry *entries[MEO_DEBUG_BUCKETS];
} MeoDebugIndex;
static size_t meo_debug_bucket(uintptr_t address) {
    return ((address >> 4) ^ (address >> 12)) % MEO_DEBUG_BUCKETS;
}

/* Entries describe suspended stacks and must remain valid until unregistered. */
typedef struct MeoDebugOwnerStack {
    struct MeoOwner *owners;
    struct MeoDebugOwnerStack *next;
} MeoDebugOwnerStack;
#endif
#ifdef MEO_INTERNAL_COROUTINE_STATE
#ifdef MEO_LIBRARY_RUNTIME
#error Experimental coroutine state is not supported in library contexts
#endif
typedef struct MeoCoroutineState MeoCoroutineState;
#endif
/* Only static descriptors and copied line numbers survive unwinding. */
typedef struct { const char *name, *path; } MeoTraceFunction;
typedef struct { const MeoTraceFunction *function; int line; } MeoTraceEntry;
typedef struct { uint32_t count; int truncated; MeoTraceEntry *entries; } MeoThrowTrace;
#ifdef MEO_TASKS
typedef struct { unsigned count; int truncated; MeoTraceEntry entries[8]; } MeoAwaitTrace;
#endif
typedef struct MeoExceptionRecord {
#ifdef MEO_TASKS
    size_t extra_references;
    int permanent, pooled;
    struct MeoExceptionRecord *origin;
#endif
    unsigned type;
    const char *name;
    const char *path;
    int line;
    void *payload;
    void (*drop_payload)(void *);
    const char *emergency_message;
    const MeoThrowTrace *trace;
    const char *debug_message;
    size_t debug_message_length;
} MeoExceptionRecord;
/* One allocation for an ordinary record and trace. Emergency records stay small. */
typedef struct { MeoExceptionRecord record; MeoThrowTrace trace; MeoTraceEntry entries[]; } MeoThrownException;
#ifdef MEO_TASKS
/* Longer deliveries own their extra sites and one reference to the original error. */
typedef struct { MeoExceptionRecord record; MeoTraceEntry extra[]; } MeoAwaitDelivery;
/* Each emergency delivery shares its immutable prefix with its producer.
   The link threads free slots, or orders live sites during synchronous printing. */
typedef struct MeoEmergencyAwait {
    MeoExceptionRecord record;
    MeoTraceEntry site;
    struct MeoEmergencyAwait *link;
} MeoEmergencyAwait;
#endif
typedef struct { uint32_t frames, awaits, emergency_awaits; } MeoTraceLimits;
typedef struct MeoRuntimeState {
    /* A retained task failure pins its slot until the last observer releases it. */
    MeoExceptionRecord emergency[4];
    MeoTraceLimits trace_limits;
#ifdef MEO_TASKS
    MeoEmergencyAwait *await_pool, *await_free;
    size_t await_capacity, await_used, await_live;
#endif
    struct MeoOwner *owners, *static_owners;
    size_t iterated_sources;
    uint8_t static_cleanup_done;
    uint8_t fatal_secondary_count;
#ifndef MEO_TASKS
    unsigned finally_depth;
#endif
    struct MeoExceptionFrame *exception_frames;
    struct MeoExceptionRecord *pending_exception;
    struct MeoCatchContext *catch_context;
    MeoAllocation *pending_expirations;
    int invalidating_subtree;
    void *program_statics;
#ifdef MEO_TASKS
    size_t live_stacks, stack_charge_kib;
#endif
    uint32_t process_exit_code;
    int process_argc;
    char **process_argv;
#ifdef MEO_INTERNAL_COROUTINE_STATE
    MeoCoroutineState *running_coroutine;
    int coroutine_fatal;
    MeoCoroutineState *coroutines;
#else
    int fatal_unwinding;
#endif
#ifdef MEO_LIBRARY_RUNTIME
    jmp_buf *fatal_boundary;
    int fatal_cleanup_active, fatal_failed;
#endif
#ifdef MEO_RUNTIME_VALIDATE
    MeoDebugOwnerStack *debug_suspended_owner_stacks;
    MeoDebugIndex *debug_index;
    MeoAllocation *debug_allocations;
    MeoWeakControl *debug_weak_controls;
    MeoWeakEntry *debug_weak_entries;
    size_t debug_live_allocations, debug_live_weak_controls, debug_live_weak_entries;
    int debug_inspection;
    uint64_t debug_serial, debug_snapshot[196];
#endif
#ifdef MEO_DEBUG_TASKS
    /* Descriptor, last terminal notice and current row. The remaining
       records live in the tasks and frames that own their storage. */
    uint64_t debug_tasks[21];
#endif
} MeoRuntimeState;
static MeoRuntimeState meo_default_runtime;
static int meo_read_limit(const char *name, uint32_t fallback, uint32_t *result) {
    const char *p = getenv(name);
    uint32_t limit = 0;
    if (!p) { *result = fallback; return 1; }
    if (!*p) goto invalid;
    for (; *p; ++p) {
        if (*p < '0' || *p > '9') goto invalid;
        unsigned digit = (unsigned)(*p - '0');
        if (limit > (UINT32_MAX - digit) / 10) goto invalid;
        limit = limit * 10 + digit;
    }
    *result = limit;
    return 1;
invalid:
    fprintf(stderr, "%s must be a decimal integer from 0 to 4294967295\n", name);
    return 0;
}
static int meo_configure_traces(MeoRuntimeState *runtime) {
    return meo_read_limit("MEO_STACK_TRACE_LIMIT", 32, &runtime->trace_limits.frames) &&
           meo_read_limit("MEO_AWAIT_TRACE_LIMIT", 8, &runtime->trace_limits.awaits) &&
           meo_read_limit("MEO_EMERGENCY_AWAIT_LIMIT", 8, &runtime->trace_limits.emergency_awaits);
}
#if defined(MEO_LIBRARY_RUNTIME) || defined(MEO_ISOLATES)
#if defined(_MSC_VER)
#define MEO_RUNTIME_THREAD_LOCAL __declspec(thread)
#elif defined(__GNUC__)
#define MEO_RUNTIME_THREAD_LOCAL __thread
#else
#error Library runtime requires supported thread-local storage
#endif
#else
#define MEO_RUNTIME_THREAD_LOCAL
#endif
/* Library entry points must activate an exclusive context per calling thread. */
static MEO_RUNTIME_THREAD_LOCAL MeoRuntimeState *meo_active_runtime = &meo_default_runtime;
#ifdef MEO_LIBRARY_RUNTIME
static int meo_runtime_thread_ready(void) { return 1; }
static int meo_runtime_context_reserve(void) { return 1; }
static void meo_runtime_context_release(void) { }
static int meo_runtime_activate(MeoRuntimeState *runtime) { meo_active_runtime = runtime; return 1; }
#endif
#define meo_owners (meo_active_runtime->owners)
#define meo_static_owners (meo_active_runtime->static_owners)
#if defined(MEO_TASKS) && defined(MEO_IOS_APP)
/* A synchronous UIKit call owns its exception bookkeeping on the host
   stack. It must never publish a fictitious running coroutine. */
typedef struct { unsigned finally_depth; MeoAwaitTrace awaits; } MeoIosCallback;
static MEO_RUNTIME_THREAD_LOCAL MeoIosCallback *meo_ios_host_callback;
#define MEO_TASK_FRAME (!meo_ios_host_callback)
#define MEO_FRAME_FIELD(field) (*(meo_ios_host_callback ? &meo_ios_host_callback->field : \
                                  &meo_active_runtime->running_coroutine->field))
#elif defined(MEO_TASKS)
#define MEO_TASK_FRAME 1
#define MEO_FRAME_FIELD(field) (meo_active_runtime->running_coroutine->field)
#endif
#ifdef MEO_TASKS
#define meo_finally_depth MEO_FRAME_FIELD(finally_depth)
#else
#define meo_finally_depth (meo_active_runtime->finally_depth)
#endif
#define meo_static_cleanup_done (meo_active_runtime->static_cleanup_done)
#define meo_exception_frames (meo_active_runtime->exception_frames)
#define meo_pending_exception (meo_active_runtime->pending_exception)
#define meo_catch_context (meo_active_runtime->catch_context)
#define meo_pending_expirations (meo_active_runtime->pending_expirations)
#define meo_invalidating_subtree (meo_active_runtime->invalidating_subtree)
#define meo_process_exit_code (meo_active_runtime->process_exit_code)
#define meo_process_argc (meo_active_runtime->process_argc)
#define meo_process_argv (meo_active_runtime->process_argv)
#ifdef MEO_RUNTIME_VALIDATE
#define meo_debug_suspended_owner_stacks (meo_active_runtime->debug_suspended_owner_stacks)
#define meo_debug_allocations (meo_active_runtime->debug_allocations)
#define meo_debug_weak_controls (meo_active_runtime->debug_weak_controls)
#define meo_debug_weak_entries (meo_active_runtime->debug_weak_entries)
#define meo_debug_live_allocations (meo_active_runtime->debug_live_allocations)
#define meo_debug_live_weak_controls (meo_active_runtime->debug_live_weak_controls)
#define meo_debug_live_weak_entries (meo_active_runtime->debug_live_weak_entries)
#endif

#ifdef MEO_INTERNAL_COROUTINE_STATE
/* Internal experiment: zero-initialize state; the caller owns the stack
   and state, serializes the isolate, switches immediately after park,
   checks for unwind on the restored stack, and finishes only off-stack. */
enum { MEO_CO_NORMAL, MEO_CO_CANCELLED, MEO_CO_FATAL };
enum { MEO_CO_UNUSED, MEO_CO_READY, MEO_CO_RUNNING, MEO_CO_SUSPENDED,
       MEO_CO_FINISHING, MEO_CO_FINISHED, MEO_CO_RETIRED };
struct MeoCoroutineState {
    MeoRuntimeState *runtime;
    MeoCoroutineState *next;
    struct MeoOwner *owners;
    struct MeoExceptionFrame *frames;
    struct MeoExceptionRecord *pending;
    struct MeoCatchContext *caught;
    int phase, cancel_requested, outcome;
    struct MeoExceptionFrame *boundary;
#ifdef MEO_TASKS
    int retain_error;
    unsigned finally_depth;
    struct MeoExceptionRecord *error;
    MeoAwaitTrace awaits;
#endif
#ifdef MEO_RUNTIME_VALIDATE
    MeoDebugOwnerStack roots;
#endif
};
static int meo_co_clear_runtime(void) {
    return !meo_owners && !meo_exception_frames && !meo_pending_exception &&
           !meo_catch_context && !meo_pending_expirations && !meo_invalidating_subtree;
}
static int meo_co_init(MeoCoroutineState *co) {
    if (!co || co->phase != MEO_CO_UNUSED || meo_active_runtime->coroutine_fatal ||
        meo_static_cleanup_done) return 0;
    *co = (MeoCoroutineState){.runtime = meo_active_runtime, .phase = MEO_CO_READY,
                             .next = meo_active_runtime->coroutines};
    meo_active_runtime->coroutines = co;
    return 1;
}
static int meo_co_cancel(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime || co->cancel_requested ||
        meo_active_runtime->coroutine_fatal ||
        (co->phase != MEO_CO_READY && co->phase != MEO_CO_SUSPENDED)) return 0;
    co->cancel_requested = 1;
    return 1;
}
static int meo_co_enter(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime ||
        (co->phase != MEO_CO_READY && co->phase != MEO_CO_SUSPENDED) ||
        meo_active_runtime->running_coroutine || !meo_co_clear_runtime()) return 0;
#ifdef MEO_RUNTIME_VALIDATE
    if (co->phase == MEO_CO_SUSPENDED) {
        MeoDebugOwnerStack *slow = meo_debug_suspended_owner_stacks, *fast = slow;
        while (fast && fast->next) {
            slow = slow->next; fast = fast->next->next;
            if (slow == fast) return 0;
        }
        MeoDebugOwnerStack **link = &meo_debug_suspended_owner_stacks;
        while (*link && *link != &co->roots) link = &(*link)->next;
        if (!*link) return 0;
        *link = co->roots.next;
        co->roots = (MeoDebugOwnerStack){0};
    }
#endif
    meo_owners = co->owners; meo_exception_frames = co->frames;
    meo_pending_exception = co->pending; meo_catch_context = co->caught;
    co->owners = NULL; co->frames = NULL; co->pending = NULL; co->caught = NULL;
    co->phase = MEO_CO_RUNNING;
    meo_active_runtime->running_coroutine = co;
    return 1;
}
static int meo_co_park(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime || co->phase != MEO_CO_RUNNING ||
        meo_active_runtime->running_coroutine != co || meo_pending_expirations ||
        meo_invalidating_subtree || co->outcome || co->cancel_requested ||
        meo_active_runtime->coroutine_fatal) return 0;
    co->owners = meo_owners; co->frames = meo_exception_frames;
    co->pending = meo_pending_exception; co->caught = meo_catch_context;
#ifdef MEO_RUNTIME_VALIDATE
    co->roots.owners = co->owners;
    co->roots.next = meo_debug_suspended_owner_stacks;
    meo_debug_suspended_owner_stacks = &co->roots;
#endif
    meo_owners = NULL; meo_exception_frames = NULL;
    meo_pending_exception = NULL; meo_catch_context = NULL;
    co->phase = MEO_CO_SUSPENDED;
    meo_active_runtime->running_coroutine = NULL;
    return 1;
}
static int meo_co_complete(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime || co->phase != MEO_CO_RUNNING ||
        meo_active_runtime->running_coroutine != co || co->boundary ||
        (!co->outcome && (co->cancel_requested || meo_active_runtime->coroutine_fatal)) ||
        !meo_co_clear_runtime()) return 0;
    co->phase = MEO_CO_FINISHING;
    return 1;
}
static int meo_co_finish(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime || co->phase != MEO_CO_FINISHING ||
        meo_active_runtime->running_coroutine != co || !meo_co_clear_runtime()) return 0;
    meo_active_runtime->running_coroutine = NULL;
    co->phase = MEO_CO_FINISHED;
    return 1;
}
static int meo_co_retire(MeoCoroutineState *co) {
    if (!co || co->runtime != meo_active_runtime || co->phase != MEO_CO_FINISHED ||
        meo_active_runtime->running_coroutine == co) return 0;
    MeoCoroutineState **link = &meo_active_runtime->coroutines;
    while (*link && *link != co) link = &(*link)->next;
    if (!*link) return 0;
    *link = co->next;
    co->next = NULL;
    co->phase = MEO_CO_RETIRED;
    return 1;
}
static MeoCoroutineState *meo_co_fatal_peer(void) {
    if (!meo_active_runtime->coroutine_fatal || meo_active_runtime->running_coroutine) return NULL;
    for (MeoCoroutineState *co = meo_active_runtime->coroutines; co; co = co->next)
        if (co->phase == MEO_CO_READY || co->phase == MEO_CO_SUSPENDED) return co;
    return NULL;
}
#endif

#ifdef MEO_RUNTIME_VALIDATE
static MeoObject *meo_payload(MeoAllocation *allocation);
static void meo_validate_runtime(int stable_state);
static void meo_debug_fail(const char *message) {
    fprintf(stderr, "MEO runtime invariant failed: %s\n", message);
    abort();
}
static void meo_debug_require(int condition, const char *message) {
    if (!condition)
        meo_debug_fail(message);
}
static int meo_debug_has_allocation(const MeoAllocation *candidate) {
    size_t bucket = meo_debug_bucket((uintptr_t)candidate);
    for (MeoAllocation *node = meo_active_runtime->debug_index->allocations[bucket]; node;
         node = node->links.debug_chain)
        if (node == candidate) return 1;
    return 0;
}
static int meo_debug_has_object(const MeoObject *candidate) {
    /* Debugger probes also query membership outside a validation pass. */
    MeoDebugIndex *index = meo_active_runtime->debug_index;
    size_t bucket = meo_debug_bucket((uintptr_t)candidate - sizeof(MeoAllocation));
    MeoAllocation *first = index ? index->allocations[bucket] : meo_debug_allocations;
    size_t steps = 0;
    for (MeoAllocation *node = first; node;
         node = index ? node->links.debug_chain : node->links.debug_next) {
        if (meo_payload(node) == candidate) return 1;
        if (++steps > meo_debug_live_allocations) return 0;
    }
    return 0;
}
static int meo_debug_has_weak_control(const MeoWeakControl *candidate) {
    size_t bucket = meo_debug_bucket((uintptr_t)candidate);
    for (MeoWeakControl *block = meo_active_runtime->debug_index->controls[bucket]; block;
         block = block->debug_chain)
        if (block == candidate) return 1;
    return 0;
}
static void meo_debug_count_weak_reference(MeoWeakControl *block) {
    if (!block)
        return;
    meo_debug_require(meo_debug_has_weak_control(block),
                     "weak reference points to an unregistered control block");
    if (block->debug_reference_count == SIZE_MAX)
        meo_debug_fail("weak reference census overflow");
    ++block->debug_reference_count;
}
/* Inspection. Only scalar copies, never additional ownership roots.
   Header, 32 (payload, parent, control, identity) rows, 32 (control, target)
   rows. Publish the version last. An incomplete registry is unavailable. */
static void meo_debug_refresh(void) {
    uint64_t *words = meo_active_runtime->debug_snapshot;
    if (meo_active_runtime->debug_inspection != 1) return;
    words[0] = 0;
    if (meo_invalidating_subtree || meo_pending_expirations) return;
    words[1] = meo_debug_live_allocations;
    words[2] = meo_debug_live_weak_controls;
    words[3] = meo_debug_live_weak_entries;
    for (size_t i = 4; i < 196; ++i) words[i] = 0;
    if (words[1] > 32 || words[2] > 32) {
        /* Large registry: describe the existing validation lists. Only the
           adapter allocates a table, and only while the isolate is paused.
           Offsets are in native pointer words on supported 64-bit hosts. */
        words[4] = (uintptr_t)meo_debug_allocations;
        words[5] = (uintptr_t)meo_debug_weak_controls;
        words[6] = sizeof(MeoAllocation) / 8;
        words[7] = offsetof(MeoAllocation, links.debug_next) / 8;
        words[8] = offsetof(MeoAllocation, links.debug_identity) / 8;
        words[9] = offsetof(MeoWeakControl, debug_next) / 8;
        words[10] = offsetof(MeoWeakControl, debug_previous) / 8;
        words[11] = offsetof(MeoAllocation, links.debug_previous) / 8;
        words[12] = offsetof(MeoAllocation, links.pending);
        words[13] = offsetof(MeoWeakControl, debug_invalidating);
        words[14] = offsetof(MeoWeakControl, weak_count);
        words[0] = 0x4d454f03;
        return;
    }
    size_t n = 0;
    for (MeoAllocation *a = meo_debug_allocations; a; a = a->links.debug_next) {
        if (n >= words[1] || a->links.pending || !a->links.debug_identity) return;
        uint64_t *row = words + 4 + 4 * n++;
        row[0] = (uintptr_t)meo_payload(a);
        row[1] = a->links.parent ? (uintptr_t)meo_payload(a->links.parent) : 0;
        row[2] = (uintptr_t)meo_payload(a)->weak_block;
        row[3] = a->links.debug_identity;
    }
    if (n != words[1]) return;
    n = 0;
    for (MeoWeakControl *w = meo_debug_weak_controls; w; w = w->debug_next) {
        if (n >= words[2] || w->debug_invalidating || !w->weak_count) return;
        uint64_t *row = words + 132 + 2 * n++;
        row[0] = (uintptr_t)w;
        row[1] = (uintptr_t)w->object;
    }
    if (n == words[2]) words[0] = 0x4d454f01;
}

static const uint64_t *meo_debug_inspect(void) {
    if (!meo_active_runtime->debug_inspection) {
#ifdef MEO_DEBUG_TASKS
        meo_active_runtime->debug_inspection = 1;
#else
        const char *flag = getenv("MEO_DEBUG_OWNERSHIP");
        meo_active_runtime->debug_inspection = flag && flag[0] == '1' && !flag[1] ? 1 : -1;
#endif
    }
    return meo_active_runtime->debug_inspection == 1 ? meo_active_runtime->debug_snapshot : NULL;
}

static void meo_debug_register_allocation(MeoAllocation *node) {
    meo_active_runtime->debug_snapshot[0] = 0;
    node->links.debug_identity = ++meo_active_runtime->debug_serial;
    node->links.debug_previous = NULL;
    node->links.debug_next = meo_debug_allocations;
    if (meo_debug_allocations)
        meo_debug_allocations->links.debug_previous = node;
    meo_debug_allocations = node;
    ++meo_debug_live_allocations;
}
static void meo_debug_unregister_allocation(MeoAllocation *node) {
    meo_active_runtime->debug_snapshot[0] = 0;
    if (node->links.debug_previous)
        node->links.debug_previous->links.debug_next = node->links.debug_next;
    else if (meo_debug_allocations == node)
        meo_debug_allocations = node->links.debug_next;
    else
        meo_debug_fail("object allocation missing from registry");
    if (node->links.debug_next)
        node->links.debug_next->links.debug_previous = node->links.debug_previous;
    if (!meo_debug_live_allocations)
        meo_debug_fail("object allocation count underflow");
    --meo_debug_live_allocations;
}
static void meo_debug_register_weak_control(MeoWeakControl *block) {
    meo_active_runtime->debug_snapshot[0] = 0;
    block->debug_invalidating = 0;
    block->debug_previous = NULL;
    block->debug_next = meo_debug_weak_controls;
    if (meo_debug_weak_controls)
        meo_debug_weak_controls->debug_previous = block;
    meo_debug_weak_controls = block;
    ++meo_debug_live_weak_controls;
}
static void meo_debug_unregister_weak_control(MeoWeakControl *block) {
    meo_active_runtime->debug_snapshot[0] = 0;
    if (block->debug_previous)
        block->debug_previous->debug_next = block->debug_next;
    else if (meo_debug_weak_controls == block)
        meo_debug_weak_controls = block->debug_next;
    else
        meo_debug_fail("weak control block missing from registry");
    if (block->debug_next)
        block->debug_next->debug_previous = block->debug_previous;
    if (!meo_debug_live_weak_controls)
        meo_debug_fail("weak control block count underflow");
    --meo_debug_live_weak_controls;
}
#endif

typedef struct MeoOwner {
    struct MeoOwner *previous;
    struct MeoOwner *static_next;
    MeoObject *volatile object;
    MeoWeakControl *volatile *weak_slot;
    void (*end_observation)(MeoObject *, struct MeoOwner *);
    struct MeoOwner *iterator_next, **iterator_previous;
    size_t *iterator_position;
    volatile int source_state;
    MeoString *text_slot;
    void *value_slot;
    void (*drop_value)(void *);
    void (*visit_value)(void *, MeoWeakReferenceVisitor);
} MeoOwner;

typedef struct MeoCatchContext {
    MeoExceptionRecord *record;
    struct MeoCatchContext *previous;
#ifdef MEO_TASKS
    MeoAwaitTrace awaits;
#endif
} MeoCatchContext;
typedef struct MeoExceptionFrame {
    jmp_buf target;
    int trace_only;
    unsigned finally_depth;
    struct MeoExceptionFrame *previous;
    const MeoTraceFunction *function;
    const volatile int *line;
#ifdef MEO_DEBUG_TASKS
    volatile uint64_t debug_frame[4]; /* site, caller, live local slots, depth */
#endif
#ifdef MEO_LIBRARY_RUNTIME
    int catches_oom;
#endif
    MeoOwner *cleanup_boundary;
    MeoCatchContext *catch_context;
} MeoExceptionFrame;
#ifdef MEO_DEBUG_TASKS
/* Skip internal exception handlers without walking the chain at each stop. */
static volatile uint64_t *meo_debug_caller(MeoExceptionFrame *frame) {
    if (!frame) return NULL;
    return frame->function ? frame->debug_frame : (volatile uint64_t *)(uintptr_t)frame->debug_frame[1];
}
#endif

static void meo_weak_release(MeoWeakControl *block);

static void meo_weak_entries_invalidate(MeoWeakControl *block);

static void meo_string_release(MeoString *text);

static void meo_cleanup_and_exit(void);

static void meo_cleanup_statics(void);

static MeoAllocation *meo_allocation(MeoObject *object) {
    return (MeoAllocation *)object - 1;
}

static MeoObject *meo_payload(MeoAllocation *allocation) {
    return (MeoObject *)(allocation + 1);
}

static MeoObject *meo_allocate_object(const MeoTypeInfo *type) {
    MeoAllocation *allocation;
    MeoObject *object;
    if (type->size > SIZE_MAX - sizeof(*allocation))
        return NULL;
    allocation = calloc(1, sizeof(*allocation) + type->size);
    if (!allocation)
        return NULL;
    object = meo_payload(allocation);
    object->type = type;
    #ifdef MEO_RUNTIME_VALIDATE
    meo_debug_register_allocation(allocation);
    #endif
    return object;
}

static void meo_link_child(MeoObject *parent, MeoObject *child) {
    MeoAllocation *owner = meo_allocation(parent);
    MeoAllocation *node = meo_allocation(child);
#ifdef MEO_RUNTIME_VALIDATE
    meo_active_runtime->debug_snapshot[0] = 0;
#endif
    node->links.parent = owner;
    node->links.next = owner->links.first_child;
    if (node->links.next)
        node->links.next->links.previous = node;
    owner->links.first_child = node;
}

static void meo_unlink(MeoAllocation *node) {
    if (node->links.previous)
        node->links.previous->links.next = node->links.next;
    else if (node->links.parent)
        node->links.parent->links.first_child = node->links.next;
    if (node->links.next)
        node->links.next->links.previous = node->links.previous;
#ifdef MEO_RUNTIME_VALIDATE
    meo_active_runtime->debug_snapshot[0] = 0;
#endif
    node->links.parent = node->links.previous = node->links.next = NULL;
}

/* Expiration queues owned subtrees until the active traversal has finished. */
static void meo_schedule_expired_subtree(MeoObject *object) {
    MeoAllocation *node = meo_allocation(object);
    if (!node->links.pending) {
        node->links.pending = 1;
        node->links.pending_next = meo_pending_expirations;
        meo_pending_expirations = node;
    }
}

static void meo_invalidate_subtree_nodes(MeoAllocation *root) {
    MeoAllocation *node = root;
#ifdef MEO_RUNTIME_VALIDATE
    meo_active_runtime->debug_snapshot[0] = 0;
#endif
    meo_invalidating_subtree = 1;
    for (;;) {
        MeoObject *object = meo_payload(node);
        if (object->weak_block) {
            MeoWeakControl *block = object->weak_block;
            object->weak_block = NULL;
            block->object = NULL;
            if (block->source_iterators) {
                --meo_active_runtime->iterated_sources;
                block->source_iterators = NULL;
            }
            meo_weak_entries_invalidate(block);
        }
        if (node->links.first_child) {
            node = node->links.first_child;
            continue;
        }
        while (node != root && !node->links.next)
            node = node->links.parent;
        if (node == root)
            break;
        node = node->links.next;
    }
    meo_invalidating_subtree = 0;
}

static void meo_reclaim_subtree(MeoAllocation *root) {
    MeoAllocation *node = root;
    for (;;) {
        MeoAllocation *parent;
        MeoObject *object;
        int last;
        if (node->links.first_child) {
            node = node->links.first_child;
            continue;
        }
        parent = node->links.parent;
        last = node == root;
        object = meo_payload(node);
        meo_unlink(node);
        for (const MeoTypeInfo *type = object->type; type; type = type->base_type)
            if (type->release_fields)
                type->release_fields(object);
        #ifdef MEO_RUNTIME_VALIDATE
        meo_debug_unregister_allocation(node);
        #endif
        free(node);
        if (last)
            return;
        node = parent;
    }
}

static void meo_detach_pending_expirations(MeoAllocation *current, MeoAllocation **ready) {
    /* Keep an active root separate from any queued ancestor before reclaiming it. */
    for (MeoAllocation *node = current->links.parent; node; node = node->links.parent) {
        if (node->links.pending) {
            meo_unlink(current);
            break;
        }
    }
    while (meo_pending_expirations) {
        MeoAllocation *node = meo_pending_expirations;
        meo_pending_expirations = node->links.pending_next;
        if (node == current) {
            node->links.pending = 0;
            node->links.pending_next = NULL;
            continue;
        }
        meo_unlink(node);
        node->links.pending_next = *ready;
        *ready = node;
    }
}

static void meo_invalidate_subtree(MeoAllocation *root) {
    MeoAllocation *ready = NULL;
    meo_invalidate_subtree_nodes(root);
    meo_detach_pending_expirations(root, &ready);
    while (ready) {
        MeoAllocation *node = ready;
        ready = node->links.pending_next;
        node->links.pending = 0;
        node->links.pending_next = NULL;
        meo_invalidate_subtree_nodes(node);
        meo_detach_pending_expirations(node, &ready);
        meo_reclaim_subtree(node);
    }
}

static void meo_destroy_subtree(MeoObject *object) {
    /* Weak-entry expiry can drop managed values inline. Keep ownership links
       intact until the active invalidation walk is done. */
    if (meo_invalidating_subtree) {
        meo_schedule_expired_subtree(object);
        return;
    }
    MeoAllocation *root = meo_allocation(object);
    #ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(0);
    #endif
    meo_invalidate_subtree(root);
    #ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(0);
    #endif
    meo_reclaim_subtree(root);
    #ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(0);
    #endif
}

/* A detected broken cleanup contract cannot safely invoke user code,
   allocator hooks, formatted output, or process exit handlers. */
static void meo_release_write(const char *message, size_t length);
static void meo_emergency_stop(const char *message, size_t length) {
    meo_release_write(message, length);
    _Exit(125);
}
#define MEO_STOP(reason) meo_emergency_stop("MEO emergency stop: " reason "\n", sizeof("MEO emergency stop: " reason "\n") - 1)

static void meo_require_cleanup_state(void) {
    if (meo_invalidating_subtree || meo_pending_expirations)
        MEO_STOP("incomplete ownership invalidation");
}

/* Check a readable chain before releasing anything. A missing boundary
   or a cycle must not trigger a second destruction of the same object. */
static void meo_check_owners(MeoOwner *head, MeoOwner *boundary, int statics) {
    MeoOwner *slow = head;
    while (head != boundary) {
        if (!head) MEO_STOP("missing cleanup boundary");
        head = statics ? head->static_next : head->previous;
        if (head == boundary) break;
        if (!head) MEO_STOP("missing cleanup boundary");
        head = statics ? head->static_next : head->previous;
        slow = statics ? slow->static_next : slow->previous;
        if (head == slow) MEO_STOP("cyclic ownership chain");
    }
}
static void meo_release_owner(void) {
    MeoOwner *owner = meo_owners;
    if (!owner || owner == owner->previous) MEO_STOP("invalid owner release");
    MeoObject *object = owner->object;
    meo_owners = owner->previous;
    if (owner->drop_value) {
        owner->drop_value(owner->value_slot);
        return;
    }
    if (owner->text_slot) {
        meo_string_release(owner->text_slot);
        return;
    }
    if (owner->weak_slot) {
        MeoWeakControl *weak = *owner->weak_slot;
        if (owner->end_observation && weak && weak->object)
            owner->end_observation(weak->object, owner);
        meo_weak_release(weak);
        return;
    }
    meo_destroy_subtree(object);
}

static void meo_heap_frame_drop(void *slot) {
    void **frame = slot;
    free(*frame);
    *frame = NULL;
}

static void meo_cleanup_to(MeoOwner *boundary) {
    if (meo_owners != boundary && (!meo_owners || meo_owners->previous != boundary))
        meo_check_owners(meo_owners, boundary, 0);
    while (meo_owners != boundary)
        meo_release_owner();
}

static void meo_exception_record_drop(void *slot) {
    MeoExceptionRecord **record = slot;
    if (!*record)
        return;
#ifdef MEO_TASKS
    /* Release long shared histories without growing the native stack. */
    for (;;) {
        MeoExceptionRecord *current = *record;
        if (current->permanent || current->extra_references) {
            if (!current->permanent) --current->extra_references;
            *record = NULL;
            return;
        }
        if (!current->origin) break;
        *record = current->origin;
        if (current->pooled) {
            MeoEmergencyAwait *node = (MeoEmergencyAwait *)current;
            node->link = meo_active_runtime->await_free;
            meo_active_runtime->await_free = node;
            --meo_active_runtime->await_live;
        } else free(current);
    }
#endif
    if ((*record)->emergency_message) {
        **record = (MeoExceptionRecord){0};
        *record = NULL;
        return;
    }
    if ((*record)->drop_payload)
        (*record)->drop_payload((*record)->payload);
    free((*record)->payload);
    free(*record);
    *record = NULL;
}

#ifdef MEO_INTERNAL_COROUTINE_STATE
static void meo_require_stack(MeoCoroutineState *co) {
    if (!co || !co->boundary) MEO_STOP("unprotected coroutine stack");
    if (co->runtime != meo_active_runtime || co->phase != MEO_CO_RUNNING)
        MEO_STOP("invalid coroutine state");
}
#endif
static void meo_check_frames(void) {
    MeoExceptionFrame *slow = meo_exception_frames, *last = NULL;
    for (MeoExceptionFrame *frame = slow; frame; frame = frame->previous) {
        last = frame;
        if (frame->previous) {
            frame = frame->previous;
            last = frame;
            slow = slow->previous;
            if (frame->previous == slow) MEO_STOP("cyclic exception frames");
        }
    }
#ifdef MEO_INTERNAL_COROUTINE_STATE
    MeoCoroutineState *co = meo_active_runtime->running_coroutine;
    if (co) {
        meo_require_stack(co);
        if (last != co->boundary) MEO_STOP("missing coroutine boundary");
    }
#else
    (void)last;
#endif
}
static void meo_exception_frame_push(MeoExceptionFrame *frame, MeoOwner *boundary) {
#ifdef MEO_INTERNAL_COROUTINE_STATE
    if (meo_active_runtime->running_coroutine)
        meo_require_stack(meo_active_runtime->running_coroutine);
#endif
    frame->finally_depth = meo_finally_depth;
    frame->trace_only = 0;
    frame->function = NULL;
#ifdef MEO_DEBUG_TASKS
    frame->debug_frame[0] = frame->debug_frame[2] = 0;
    volatile uint64_t *caller = meo_debug_caller(meo_exception_frames);
    frame->debug_frame[1] = (uintptr_t)caller;
    frame->debug_frame[3] = caller ? caller[3] + 1 : 1;
#endif
    frame->line = NULL;
#ifdef MEO_LIBRARY_RUNTIME
    frame->catches_oom = 0;
#endif
    frame->previous = meo_exception_frames;
    frame->cleanup_boundary = boundary;
    frame->catch_context = meo_catch_context;
    meo_exception_frames = frame;
}

static void meo_exception_frame_pop(MeoExceptionFrame *frame) {
    if (!frame || meo_exception_frames != frame) MEO_STOP("exception frame mismatch");
    meo_exception_frames = frame->previous;
    meo_catch_context = frame->catch_context;
}

static void meo_exception_track(MeoOwner *owner, MeoExceptionRecord **record) {
    *owner = (MeoOwner){.previous = meo_owners, .value_slot = record,
                       .drop_value = meo_exception_record_drop};
    meo_owners = owner;
}

static void meo_exception_untrack(MeoOwner *owner) {
    if (!owner || meo_owners != owner) MEO_STOP("owner mismatch");
    meo_owners = owner->previous;
}

static MeoExceptionRecord *meo_exception_take_pending(void) {
    MeoExceptionRecord *record = meo_pending_exception;
    meo_pending_exception = NULL;
    return record;
}

static int meo_exception_matches(const MeoExceptionRecord *record, unsigned type) {
    return record && record->type == type;
}

static void meo_exception_forward(void);
static void meo_exception_jump(void) {
    meo_require_cleanup_state();
    meo_check_frames();
    MeoExceptionFrame *frame = meo_exception_frames;
    if (!frame) {
        fputs("MEO exception raised without a handler\n", stderr);
        meo_exception_record_drop(&meo_pending_exception);
        meo_cleanup_and_exit();
    }
    meo_cleanup_to(frame->cleanup_boundary);
    meo_catch_context = frame->catch_context;
    meo_finally_depth = frame->finally_depth;
    if (frame->trace_only) {
        meo_exception_frame_pop(frame);
        meo_exception_forward();
        abort();
    }
    longjmp(frame->target, 1);
}

/* Size the single record allocation from live frames, never the requested maximum. */
static size_t meo_throw_storage_size(void) {
    meo_check_frames();
    size_t count = 0, limit = meo_active_runtime->trace_limits.frames;
    size_t capacity = (SIZE_MAX - sizeof(MeoThrownException)) / sizeof(MeoTraceEntry);
    if (limit > capacity) limit = capacity;
    for (MeoExceptionFrame *frame = meo_exception_frames; frame && count < limit; frame = frame->previous)
        if (frame->function) ++count;
    return sizeof(MeoThrownException) + count * sizeof(MeoTraceEntry);
}
static void meo_capture_trace(MeoThrownException *storage, size_t bytes) {
    MeoThrowTrace *trace = &storage->trace;
    size_t capacity = (bytes - sizeof(*storage)) / sizeof(MeoTraceEntry);
    *trace = (MeoThrowTrace){.entries = storage->entries};
    if (!meo_active_runtime->trace_limits.frames) return;
    for (MeoExceptionFrame *frame = meo_exception_frames; frame; frame = frame->previous) {
        if (!frame->function) continue;
        if (trace->count == capacity) {
            trace->truncated = 1;
            break;
        }
        trace->entries[trace->count++] = (MeoTraceEntry){frame->function, *frame->line};
    }
}
static volatile unsigned meo_debug_exception_breakpoint_sink;
static void meo_debug_exception_breakpoint(void) {
    meo_debug_exception_breakpoint_sink++;
}
static void meo_debug_exception_hook(MeoExceptionRecord *record, int with_awaits) {
    if (getenv("MEO_DEBUG_EXCEPTION_MARKER")) {
        const char *name = record->name ? record->name : "";
        const char *path = record->path ? record->path : "";
        size_t message_length = record->debug_message ? record->debug_message_length : 0;
        char await_text[4096];
        size_t await_length = 0;
        await_text[0] = '\0';
#ifdef MEO_TASKS
        if (with_awaits && meo_active_runtime && meo_active_runtime->running_coroutine) {
            MeoAwaitTrace *awaits = &meo_active_runtime->running_coroutine->awaits;
            unsigned count = awaits->count <= 8 ? awaits->count : 0;
            int truncated = awaits->truncated || awaits->count > 8;
            for (unsigned i = 0; i < count && await_length + 1 < sizeof(await_text); ++i) {
                MeoTraceEntry entry = awaits->entries[i];
                int written = snprintf(await_text + await_length,
                    sizeof(await_text) - await_length, "awaited by %s (%s:%d)\n",
                    entry.function && entry.function->name ? entry.function->name : "",
                    entry.function && entry.function->path ? entry.function->path : "",
                    entry.line);
                if (written < 0 || (size_t)written >= sizeof(await_text) - await_length)
                    break;
                await_length += (size_t)written;
            }
            if (truncated) {
                int written = snprintf(await_text + await_length,
                    sizeof(await_text) - await_length, "  ... later awaits omitted\n");
                if (written >= 0 && (size_t)written < sizeof(await_text) - await_length)
                    await_length += (size_t)written;
            }
        }
#endif
        char runtime_text[8192];
        size_t runtime_length = 0;
        static const char runtime_token[] = "\n__MEO_DEBUG_EXCEPTION_TRACE__\n";
        const MeoThrowTrace *runtime_trace = record->trace;
        if (runtime_trace) {
            for (unsigned i = 0; i < runtime_trace->count &&
                                 runtime_length + 1 < sizeof(runtime_text); ++i) {
                MeoTraceEntry entry = runtime_trace->entries[i];
                int written = snprintf(runtime_text + runtime_length,
                    sizeof(runtime_text) - runtime_length, "runtime at %s (%s:%d)\n",
                    entry.function && entry.function->name ? entry.function->name : "",
                    entry.function && entry.function->path ? entry.function->path : "",
                    entry.line);
                if (written < 0 || (size_t)written >= sizeof(runtime_text) - runtime_length)
                    break;
                runtime_length += (size_t)written;
            }
            if (runtime_trace->truncated) {
                int written = snprintf(runtime_text + runtime_length,
                    sizeof(runtime_text) - runtime_length,
                    "  ... older runtime frames omitted\n");
                if (written >= 0 && (size_t)written < sizeof(runtime_text) - runtime_length)
                    runtime_length += (size_t)written;
            }
        }
        size_t total_length = message_length + (await_length ? await_length + 1 : 0) +
            (runtime_length ? sizeof(runtime_token) - 1 + runtime_length : 0);
        fprintf(stderr, "\n__MEO_DEBUG_EXCEPTION_BEGIN__\n%s\n%s\n%d\n%llu\n",
                name, path, record->line, (unsigned long long)total_length);
        if (message_length)
            fwrite(record->debug_message, 1, message_length, stderr);
        if (await_length) {
            fputc('\n', stderr);
            fwrite(await_text, 1, await_length, stderr);
        }
        if (runtime_length) {
            fwrite(runtime_token, 1, sizeof(runtime_token) - 1, stderr);
            fwrite(runtime_text, 1, runtime_length, stderr);
        }
        fputs("\n__MEO_DEBUG_EXCEPTION_END__\n", stderr);
        fflush(stderr);
    }
    meo_debug_exception_breakpoint();
}
static void meo_print_trace(const MeoExceptionRecord *record) {
    const MeoThrowTrace *trace = record->trace;
    if (!trace) return;
    for (unsigned i = 0; i < trace->count; ++i) {
        MeoTraceEntry entry = trace->entries[i];
        fprintf(stderr, "  at %s (%s:%d)\n", entry.function->name, entry.function->path, entry.line);
    }
    if (trace->truncated) fputs("  ... older frames omitted\n", stderr);
}
#ifdef MEO_TASKS
#define meo_await_trace MEO_FRAME_FIELD(awaits)
static void meo_print_awaits(const MeoAwaitTrace *trace, MeoExceptionRecord *record) {
    size_t local = sizeof(trace->entries) / sizeof(trace->entries[0]);
    /* Only one coroutine runs in this runtime. Thread the retained sites
       oldest first without allocating, recursing or changing their owners. */
    MeoEmergencyAwait *next = NULL;
    for (MeoExceptionRecord *p = record; p->pooled; p = p->origin) {
        MeoEmergencyAwait *node = (MeoEmergencyAwait *)p;
        node->link = next;
        next = node;
    }
    for (unsigned i = 0; i < trace->count; ++i) {
        MeoTraceEntry entry;
        if (i < local) entry = trace->entries[i];
        else if (next) { entry = next->site; next = next->link; }
        else entry = ((const MeoAwaitDelivery *)record)->extra[i - local];
        fprintf(stderr, "  awaited by %s (%s:%d)\n", entry.function->name, entry.function->path, entry.line);
    }
    if (trace->truncated) fputs("  ... later awaits omitted\n", stderr);
}
#endif
static void meo_exception_raise_record(MeoExceptionRecord *record) {
#ifdef MEO_TASKS
    meo_await_trace.count = 0;
    meo_await_trace.truncated = 0;
#endif
    meo_pending_exception = record;
    meo_exception_jump();
}

/* No heap allocation, formatting or trace capture on the emergency path. */
static void meo_out_of_memory(const char *message) {
    MeoRuntimeState *runtime = meo_active_runtime;
    MeoExceptionFrame *frame = meo_exception_frames;
#ifdef MEO_LIBRARY_RUNTIME
    /* An unhandled allocation failure must poison the export context even
       if the very first release blocks before reaching the ABI boundary. */
    while (frame && !frame->catches_oom) frame = frame->previous;
#endif
    if (!frame) {
        fputs(message, stderr);
        meo_cleanup_and_exit();
    }
    for (size_t i = 0; i < sizeof(runtime->emergency) / sizeof(runtime->emergency[0]); ++i) {
        MeoExceptionRecord *record = &runtime->emergency[i];
        if (record->emergency_message) continue;
        *record = (MeoExceptionRecord){.type = MEO_OOM_TYPE, .name = "OutOfMemoryException",
                                     .path = "<runtime>", .emergency_message = message};
        meo_exception_raise_record(record);
        abort();
    }
    fputs("MEO emergency exception storage exhausted\n", stderr);
    meo_cleanup_and_exit();
}
static void meo_report_uncaught(void) {
    if (meo_pending_exception->emergency_message)
        fputs(meo_pending_exception->emergency_message, stderr);
    else
        fprintf(stderr, "MEO uncaught exception '%s' at %s:%d\n",
                meo_pending_exception->name, meo_pending_exception->path, meo_pending_exception->line);
    if (meo_pending_exception->debug_message_length && meo_pending_exception->debug_message)
        fprintf(stderr, "  message: %.*s\n", (int)meo_pending_exception->debug_message_length,
                meo_pending_exception->debug_message);
    meo_print_trace(meo_pending_exception);
#ifdef MEO_TASKS
    meo_print_awaits(&meo_await_trace, meo_pending_exception);
#endif
}
/* A control jump carries no exception record. An ordinary exception raised
   inside a finalizer can still be caught locally during a control jump. */
static int meo_control_unwinding(void) {
#ifdef MEO_INTERNAL_COROUTINE_STATE
    MeoCoroutineState *co = meo_active_runtime->running_coroutine;
    return co && co->outcome;
#else
    return meo_active_runtime->fatal_unwinding;
#endif
}
static int meo_fatal_unwinding(void) {
#ifdef MEO_INTERNAL_COROUTINE_STATE
    return meo_active_runtime->coroutine_fatal;
#else
    return meo_active_runtime->fatal_unwinding;
#endif
}
/* Keep secondary reporting bounded without allocating exception records. */
static int meo_report_secondary(void) {
    if (!meo_fatal_unwinding()) return 1;
    uint8_t *count = &meo_active_runtime->fatal_secondary_count;
    if (*count < 8) { ++*count; return 1; }
    if (*count == 8) {
        ++*count;
        fputs("MEO further secondary failures omitted\n", stderr);
    }
    return 0;
}
static void meo_finish_fatal(void);
#ifdef MEO_INTERNAL_COROUTINE_STATE
static void meo_co_unwind(int outcome) {
    MeoCoroutineState *co = meo_active_runtime->running_coroutine;
    meo_require_stack(co);
    meo_require_cleanup_state();
    meo_check_frames();
    if (outcome == MEO_CO_FATAL) {
        int secondary = meo_active_runtime->coroutine_fatal;
        meo_active_runtime->coroutine_fatal = 1;
        if (secondary && meo_report_secondary())
            fputs("MEO secondary fatal failure during cleanup\n", stderr);
        if (co->outcome == MEO_CO_CANCELLED && meo_report_secondary())
            fputs("MEO fatal failure during cancellation\n", stderr);
    }
    co->outcome = meo_active_runtime->coroutine_fatal ? MEO_CO_FATAL : outcome;
    meo_exception_record_drop(&meo_pending_exception);
    meo_exception_jump();
}
#ifdef MEO_ISOLATES
static int meo_isolate_stopping(void);
#endif
static void meo_co_checkpoint(void) {
    MeoCoroutineState *co = meo_active_runtime->running_coroutine;
    meo_require_stack(co);
#ifdef MEO_ISOLATES
    if (!co->outcome && meo_isolate_stopping()) meo_co_unwind(MEO_CO_CANCELLED);
#endif
    if (!co->outcome && (meo_active_runtime->coroutine_fatal || co->cancel_requested))
        meo_co_unwind(MEO_CO_CANCELLED);
}
static int meo_co_run(int (*entry)(void), int *result) {
    MeoCoroutineState *co = meo_active_runtime->running_coroutine;
    MeoExceptionFrame boundary;
    if (!co || co->runtime != meo_active_runtime || co->phase != MEO_CO_RUNNING ||
        co->boundary || !meo_co_clear_runtime()) MEO_STOP("invalid coroutine entry");
    co->boundary = &boundary;
    meo_exception_frame_push(&boundary, NULL);
    if (setjmp(boundary.target) == 0) {
        meo_co_checkpoint();
        *result = entry();
        meo_exception_frame_pop(&boundary);
        co->boundary = NULL;
        return MEO_CO_NORMAL;
    }
    meo_exception_frame_pop(&boundary);
    co->boundary = NULL;
#ifdef MEO_TASKS
    if (meo_pending_exception && co->retain_error) {
        co->error = meo_exception_take_pending();
        return MEO_CO_NORMAL;
    }
#endif
    if (meo_pending_exception) {
        meo_report_uncaught();
        meo_exception_record_drop(&meo_pending_exception);
        meo_active_runtime->coroutine_fatal = 1;
        co->outcome = MEO_CO_FATAL;
    }
    if (!co->outcome) abort();
    return co->outcome;
}
static int meo_co_shutdown(void) {
    if (meo_active_runtime->coroutines || meo_active_runtime->running_coroutine ||
        !meo_co_clear_runtime() || meo_static_cleanup_done) return 0;
    meo_cleanup_statics();
    return 1;
}
#endif
static void meo_exception_finally_failure(MeoExceptionRecord **saved) {
    MeoExceptionRecord *secondary = meo_exception_take_pending();
    if (!secondary) {
        if (!meo_control_unwinding()) abort();
        if (*saved && meo_fatal_unwinding() && meo_report_secondary())
            fprintf(stderr, "MEO exception superseded by fatal failure: %s\n", (*saved)->name);
        meo_exception_record_drop(saved);
        return;
    }
    if (meo_report_secondary())
        fprintf(stderr, "MEO secondary exception in finally: %s\n", secondary->name);
    meo_exception_record_drop(&secondary);
}
static void meo_exception_rethrow(void) {
    MeoExceptionRecord *record;
    if (!meo_catch_context || !meo_catch_context->record) {
        fputs("MEO rethrow outside catch\n", stderr);
        meo_cleanup_and_exit();
    }
    record = meo_catch_context->record;
    for (MeoOwner *owner = meo_owners; owner; owner = owner->previous)
        if (owner->drop_value == meo_exception_record_drop &&
            *(MeoExceptionRecord **)owner->value_slot == record) {
            *(MeoExceptionRecord **)owner->value_slot = NULL;
            break;
        }
#ifdef MEO_TASKS
    meo_await_trace = meo_catch_context->awaits;
#endif
    meo_pending_exception = record;
    meo_exception_jump();
}

static void meo_exception_forward(void) {
    MeoExceptionFrame *frame = meo_exception_frames;
    if (!meo_pending_exception && meo_control_unwinding()) {
        if (frame) meo_exception_jump();
        meo_finish_fatal();
    }
    if (!meo_pending_exception) {
        fputs("MEO missing pending exception\n", stderr);
        meo_cleanup_and_exit();
    }
    if (!frame) {
        meo_report_uncaught();
        meo_exception_record_drop(&meo_pending_exception);
        meo_cleanup_and_exit();
    }
    meo_exception_jump();
}

static void meo_cleanup_and_exit(void) {
    meo_require_cleanup_state();
#ifdef MEO_INTERNAL_COROUTINE_STATE
    if (meo_active_runtime->running_coroutine) meo_co_unwind(MEO_CO_FATAL);
    meo_check_frames();
    if (meo_active_runtime->coroutines || meo_exception_frames) MEO_STOP("fatal outside coroutine boundary");
#else
#ifdef MEO_LIBRARY_RUNTIME
    /* A release can block during the first frame unwind. Keep the context
       busy through that wait. Only user frames can handle another fault. */
    if (meo_active_runtime->fatal_cleanup_active && !meo_exception_frames)
        MEO_STOP("recursive library cleanup");
    if (meo_active_runtime->fatal_boundary) meo_active_runtime->fatal_cleanup_active = 1;
#endif
    if (meo_exception_frames) {
        meo_check_frames();
        if (meo_active_runtime->fatal_unwinding && meo_report_secondary())
            fputs("MEO secondary fatal failure during cleanup\n", stderr);
        meo_active_runtime->fatal_unwinding = 1;
        meo_exception_record_drop(&meo_pending_exception);
        meo_exception_jump();
    }
#endif
    meo_finish_fatal();
}
/* Only the outer boundary may drain statics and poison a library context. */
static void meo_finish_fatal(void) {
    meo_require_cleanup_state();
    meo_cleanup_to(NULL);
    meo_cleanup_statics();
#ifdef MEO_LIBRARY_RUNTIME
    if (meo_active_runtime->fatal_boundary) {
        meo_exception_record_drop(&meo_pending_exception);
        meo_exception_frames = NULL;
        meo_catch_context = NULL;
        meo_active_runtime->fatal_failed = 1;
        meo_active_runtime->fatal_cleanup_active = 0;
        longjmp(*meo_active_runtime->fatal_boundary, 1);
    }
#endif
    exit(EXIT_FAILURE);
}

static void meo_track_static_owner(MeoOwner *owner, MeoObject *object) {
    *owner = (MeoOwner){.static_next = meo_static_owners, .object = object};
    meo_static_owners = owner;
}

static void meo_track_static_weak(MeoOwner *owner, MeoWeakControl **slot) {
    *owner = (MeoOwner){.static_next = meo_static_owners, .weak_slot = slot};
    meo_static_owners = owner;
}

static void meo_track_static_text(MeoOwner *owner, MeoString *slot) {
    *owner = (MeoOwner){.static_next = meo_static_owners, .text_slot = slot};
    meo_static_owners = owner;
}

static void meo_track_static_value(MeoOwner *owner, void *slot, void (*drop)(void *),
                                   void (*visit)(void *, MeoWeakReferenceVisitor)) {
    *owner = (MeoOwner){.static_next = meo_static_owners, .value_slot = slot,
                       .drop_value = drop, .visit_value = visit};
    meo_static_owners = owner;
}

static void meo_cleanup_statics(void) {
    if (meo_static_cleanup_done)
        return;
    meo_check_owners(meo_static_owners, NULL, 1);
    meo_static_cleanup_done = 1;
    while (meo_static_owners) {
        MeoOwner *owner = meo_static_owners;
        meo_static_owners = owner->static_next;
        if (owner->drop_value)
            owner->drop_value(owner->value_slot);
        else if (owner->text_slot)
            meo_string_release(owner->text_slot);
        else if (owner->weak_slot)
            meo_weak_release(*owner->weak_slot);
        else if (owner->object)
            meo_destroy_subtree(owner->object);
    }
}

static void meo_track_value(MeoOwner *owner, void *slot, void (*drop)(void *),
                           void (*visit)(void *, MeoWeakReferenceVisitor)) {
    *owner = (MeoOwner){.previous = meo_owners, .value_slot = slot,
                       .drop_value = drop, .visit_value = visit};
    meo_owners = owner;
}

static void meo_native_array_drop(void *slot) { free(*(void **)slot); }

static void meo_track_owner(MeoOwner *owner, MeoObject *object) {
    *owner = (MeoOwner){.previous = meo_owners, .object = object};
    meo_owners = owner;
}

static void meo_disarm_owner(MeoOwner *owner) {
    if (!owner || meo_owners != owner) MEO_STOP("owner mismatch");
    meo_owners = owner->previous;
}

static void meo_disarm_owner_any(MeoOwner *owner) {
    MeoOwner **link = &meo_owners;
    while (*link && *link != owner)
        link = &(*link)->previous;
    if (!*link)
        abort();
    *link = owner->previous;
}

static void *meo_new_owner(MeoOwner *owner, const MeoTypeInfo *type) {
    MeoObject *object = meo_allocate_object(type);
    if (!object) {
        meo_out_of_memory("MEO object allocation failed\n");
    }
    meo_track_owner(owner, object);
    return object;
}

static int meo_weak_retain(MeoWeakControl *block) {
    if (block->weak_count == UINT32_MAX)
        return 0;
    ++block->weak_count;
    return 1;
}

static MeoWeakControl *meo_weak_acquire(MeoObject *object) {
    MeoWeakControl *block = object->weak_block;
    if (block)
        return meo_weak_retain(block) ? block : NULL;
    block = malloc(sizeof(*block));
    if (!block)
        return NULL;
    block->object = object;
    block->weak_count = 1;
    block->collection_entries = NULL;
    block->source_iterators = NULL;
    object->weak_block = block;
    #ifdef MEO_RUNTIME_VALIDATE
    meo_debug_register_weak_control(block);
    #endif
    return block;
}

static void meo_weak_release(MeoWeakControl *block) {
    if (!block)
        return;
    if (!block->weak_count)
        abort();
    if (--block->weak_count)
        return;
    #ifdef MEO_RUNTIME_VALIDATE
    if (block->collection_entries)
        meo_debug_fail("weak block freed with linked collection entries");
    #endif
    if (block->object)
        block->object->weak_block = NULL;
    #ifdef MEO_RUNTIME_VALIDATE
    meo_debug_unregister_weak_control(block);
    #endif
    free(block);
}

static void meo_weak_failure(void) {
    meo_out_of_memory("MEO weak handle acquisition failed\n");
}

static MeoWeakControl *meo_weak_from_owner(MeoObject *object) {
    if (!object)
        return NULL;
    MeoWeakControl *block = meo_weak_acquire(object);
    if (!block)
        meo_weak_failure();
    return block;
}

static MeoWeakControl *meo_weak_copy(MeoWeakControl *block) {
    if (block && !meo_weak_retain(block))
        meo_weak_failure();
    return block;
}

static void meo_track_weak(MeoOwner *entry, MeoWeakControl *volatile *slot) {
    *entry = (MeoOwner){.previous = meo_owners, .weak_slot = slot};
    meo_owners = entry;
}

static void meo_weak_replace(MeoWeakControl *volatile *slot, MeoWeakControl *owned) {
    MeoWeakControl *previous = *slot;
    *slot = owned;
    meo_weak_release(previous);
}

static MeoObject *meo_weak_target(MeoWeakControl *block) {
    return block ? block->object : NULL;
}
