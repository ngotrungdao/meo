typedef struct VoObject VoObject;
typedef struct VoString VoString;
typedef struct VoWeakControl VoWeakControl;
typedef void (*VoWeakReferenceVisitor)(VoWeakControl *);
typedef struct VoTypeInfo {
    size_t size;
    void (*release_fields)(VoObject *);
    const struct VoTypeInfo *base_type;
#ifdef VO4_RUNTIME_VALIDATE
    void (*visit_weak_references)(VoObject *, VoWeakReferenceVisitor);
#endif
} VoTypeInfo;
typedef struct VoWeakEntry VoWeakEntry;
struct VoWeakControl {
    VoObject *object;
    uint32_t weak_count;
    VoWeakEntry *collection_entries;
    struct VoOwner *source_iterators;
#ifdef VO4_RUNTIME_VALIDATE
    size_t debug_reference_count;
    int debug_invalidating;
    struct VoWeakControl *debug_previous, *debug_next;
#endif
};
struct VoObject {
    const VoTypeInfo *type;
    VoWeakControl *weak_block;
};

/* Ownership links live in the allocation prefix, outside the object header. */
typedef union VoAllocation VoAllocation;
union VoAllocation {
    struct {
        VoAllocation *parent, *first_child, *next, *previous;
        VoAllocation *pending_next;
        int pending;
        #ifdef VO4_RUNTIME_VALIDATE
        VoAllocation *debug_previous, *debug_next;
        int debug_owned;
        #endif
    } links;
    long double alignment;
    void *pointer_alignment;
};

#ifdef VO4_RUNTIME_VALIDATE
/* Entries describe suspended stacks and must remain valid until unregistered. */
typedef struct VoDebugOwnerStack {
    struct VoOwner *owners;
    struct VoDebugOwnerStack *next;
} VoDebugOwnerStack;
#endif
#ifdef VO4_INTERNAL_COROUTINE_STATE
#ifdef VO4_LIBRARY_RUNTIME
#error Experimental coroutine state is not supported in library contexts
#endif
typedef struct VoCoroutineState VoCoroutineState;
#endif
/* Only static descriptors and copied line numbers survive unwinding. */
typedef struct { const char *name, *path; } VoTraceFunction;
typedef struct { const VoTraceFunction *function; int line; } VoTraceEntry;
typedef struct { uint32_t count; int truncated; VoTraceEntry *entries; } VoThrowTrace;
#ifdef VO4_TASKS
typedef struct { unsigned count; int truncated; VoTraceEntry entries[8]; } VoAwaitTrace;
#endif
typedef struct VoExceptionRecord {
#ifdef VO4_TASKS
    size_t extra_references;
    int permanent, pooled;
    struct VoExceptionRecord *origin;
#endif
    unsigned type;
    const char *name;
    const char *path;
    int line;
    void *payload;
    void (*drop_payload)(void *);
    const char *emergency_message;
    const VoThrowTrace *trace;
    const char *debug_message;
    size_t debug_message_length;
} VoExceptionRecord;
/* One allocation for an ordinary record and trace. Emergency records stay small. */
typedef struct { VoExceptionRecord record; VoThrowTrace trace; VoTraceEntry entries[]; } VoThrownException;
#ifdef VO4_TASKS
/* Longer deliveries own their extra sites and one reference to the original error. */
typedef struct { VoExceptionRecord record; VoTraceEntry extra[]; } VoAwaitDelivery;
/* Each emergency delivery shares its immutable prefix with its producer.
   The link threads free slots, or orders live sites during synchronous printing. */
typedef struct VoEmergencyAwait {
    VoExceptionRecord record;
    VoTraceEntry site;
    struct VoEmergencyAwait *link;
} VoEmergencyAwait;
#endif
typedef struct { uint32_t frames, awaits, emergency_awaits; } VoTraceLimits;
typedef struct VoRuntimeState {
    /* A retained task failure pins its slot until the last observer releases it. */
    VoExceptionRecord emergency[4];
    VoTraceLimits trace_limits;
#ifdef VO4_TASKS
    VoEmergencyAwait *await_pool, *await_free;
    size_t await_capacity, await_used, await_live;
#endif
    struct VoOwner *owners, *static_owners;
    size_t iterated_sources;
    uint8_t static_cleanup_done;
    uint8_t fatal_secondary_count;
#ifndef VO4_TASKS
    unsigned finally_depth;
#endif
    struct VoExceptionFrame *exception_frames;
    struct VoExceptionRecord *pending_exception;
    struct VoCatchContext *catch_context;
    VoAllocation *pending_expirations;
    int invalidating_subtree;
    void *program_statics;
#ifdef VO4_TASKS
    size_t live_stacks, stack_charge_kib;
#endif
    uint32_t process_exit_code;
    int process_argc;
    char **process_argv;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    VoCoroutineState *running_coroutine;
    int coroutine_fatal;
    VoCoroutineState *coroutines;
#else
    int fatal_unwinding;
#endif
#ifdef VO4_LIBRARY_RUNTIME
    jmp_buf *fatal_boundary;
    int fatal_cleanup_active, fatal_failed;
#endif
#ifdef VO4_RUNTIME_VALIDATE
    VoDebugOwnerStack *debug_suspended_owner_stacks;
    VoAllocation *debug_allocations;
    VoWeakControl *debug_weak_controls;
    VoWeakEntry *debug_weak_entries;
    size_t debug_live_allocations, debug_live_weak_controls, debug_live_weak_entries;
#endif
} VoRuntimeState;
static VoRuntimeState vo_default_runtime;
static int vo_read_limit(const char *name, uint32_t fallback, uint32_t *result) {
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
static int vo_configure_traces(VoRuntimeState *runtime) {
    return vo_read_limit("VO4_STACK_TRACE_LIMIT", 32, &runtime->trace_limits.frames) &&
           vo_read_limit("VO4_AWAIT_TRACE_LIMIT", 8, &runtime->trace_limits.awaits) &&
           vo_read_limit("VO4_EMERGENCY_AWAIT_LIMIT", 8, &runtime->trace_limits.emergency_awaits);
}
#if defined(VO4_LIBRARY_RUNTIME) || defined(VO4_ISOLATES)
#if defined(_MSC_VER)
#define VO4_RUNTIME_THREAD_LOCAL __declspec(thread)
#elif defined(__GNUC__)
#define VO4_RUNTIME_THREAD_LOCAL __thread
#else
#error Library runtime requires supported thread-local storage
#endif
#else
#define VO4_RUNTIME_THREAD_LOCAL
#endif
/* Library entry points must activate an exclusive context per calling thread. */
static VO4_RUNTIME_THREAD_LOCAL VoRuntimeState *vo_active_runtime = &vo_default_runtime;
#ifdef VO4_LIBRARY_RUNTIME
static int vo_runtime_thread_ready(void) { return 1; }
static int vo_runtime_context_reserve(void) { return 1; }
static void vo_runtime_context_release(void) { }
static int vo_runtime_activate(VoRuntimeState *runtime) { vo_active_runtime = runtime; return 1; }
#endif
#define vo_owners (vo_active_runtime->owners)
#define vo_static_owners (vo_active_runtime->static_owners)
#ifdef VO4_TASKS
#define vo_finally_depth (vo_active_runtime->running_coroutine->finally_depth)
#else
#define vo_finally_depth (vo_active_runtime->finally_depth)
#endif
#define vo_static_cleanup_done (vo_active_runtime->static_cleanup_done)
#define vo_exception_frames (vo_active_runtime->exception_frames)
#define vo_pending_exception (vo_active_runtime->pending_exception)
#define vo_catch_context (vo_active_runtime->catch_context)
#define vo_pending_expirations (vo_active_runtime->pending_expirations)
#define vo_invalidating_subtree (vo_active_runtime->invalidating_subtree)
#define vo_process_exit_code (vo_active_runtime->process_exit_code)
#define vo_process_argc (vo_active_runtime->process_argc)
#define vo_process_argv (vo_active_runtime->process_argv)
#ifdef VO4_RUNTIME_VALIDATE
#define vo_debug_suspended_owner_stacks (vo_active_runtime->debug_suspended_owner_stacks)
#define vo_debug_allocations (vo_active_runtime->debug_allocations)
#define vo_debug_weak_controls (vo_active_runtime->debug_weak_controls)
#define vo_debug_weak_entries (vo_active_runtime->debug_weak_entries)
#define vo_debug_live_allocations (vo_active_runtime->debug_live_allocations)
#define vo_debug_live_weak_controls (vo_active_runtime->debug_live_weak_controls)
#define vo_debug_live_weak_entries (vo_active_runtime->debug_live_weak_entries)
#endif

#ifdef VO4_INTERNAL_COROUTINE_STATE
/* Internal experiment: zero-initialize state; the caller owns the stack
   and state, serializes the isolate, switches immediately after park,
   checks for unwind on the restored stack, and finishes only off-stack. */
enum { VO_CO_NORMAL, VO_CO_CANCELLED, VO_CO_FATAL };
enum { VO_CO_UNUSED, VO_CO_READY, VO_CO_RUNNING, VO_CO_SUSPENDED,
       VO_CO_FINISHING, VO_CO_FINISHED, VO_CO_RETIRED };
struct VoCoroutineState {
    VoRuntimeState *runtime;
    VoCoroutineState *next;
    struct VoOwner *owners;
    struct VoExceptionFrame *frames;
    struct VoExceptionRecord *pending;
    struct VoCatchContext *caught;
    int phase, cancel_requested, outcome;
    struct VoExceptionFrame *boundary;
#ifdef VO4_TASKS
    int retain_error;
    unsigned finally_depth;
    struct VoExceptionRecord *error;
    VoAwaitTrace awaits;
#endif
#ifdef VO4_RUNTIME_VALIDATE
    VoDebugOwnerStack roots;
#endif
};
static int vo_co_clear_runtime(void) {
    return !vo_owners && !vo_exception_frames && !vo_pending_exception &&
           !vo_catch_context && !vo_pending_expirations && !vo_invalidating_subtree;
}
static int vo_co_init(VoCoroutineState *co) {
    if (!co || co->phase != VO_CO_UNUSED || vo_active_runtime->coroutine_fatal ||
        vo_static_cleanup_done) return 0;
    *co = (VoCoroutineState){.runtime = vo_active_runtime, .phase = VO_CO_READY,
                             .next = vo_active_runtime->coroutines};
    vo_active_runtime->coroutines = co;
    return 1;
}
static int vo_co_cancel(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime || co->cancel_requested ||
        vo_active_runtime->coroutine_fatal ||
        (co->phase != VO_CO_READY && co->phase != VO_CO_SUSPENDED)) return 0;
    co->cancel_requested = 1;
    return 1;
}
static int vo_co_enter(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime ||
        (co->phase != VO_CO_READY && co->phase != VO_CO_SUSPENDED) ||
        vo_active_runtime->running_coroutine || !vo_co_clear_runtime()) return 0;
#ifdef VO4_RUNTIME_VALIDATE
    if (co->phase == VO_CO_SUSPENDED) {
        VoDebugOwnerStack *slow = vo_debug_suspended_owner_stacks, *fast = slow;
        while (fast && fast->next) {
            slow = slow->next; fast = fast->next->next;
            if (slow == fast) return 0;
        }
        VoDebugOwnerStack **link = &vo_debug_suspended_owner_stacks;
        while (*link && *link != &co->roots) link = &(*link)->next;
        if (!*link) return 0;
        *link = co->roots.next;
        co->roots = (VoDebugOwnerStack){0};
    }
#endif
    vo_owners = co->owners; vo_exception_frames = co->frames;
    vo_pending_exception = co->pending; vo_catch_context = co->caught;
    co->owners = NULL; co->frames = NULL; co->pending = NULL; co->caught = NULL;
    co->phase = VO_CO_RUNNING;
    vo_active_runtime->running_coroutine = co;
    return 1;
}
static int vo_co_park(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime || co->phase != VO_CO_RUNNING ||
        vo_active_runtime->running_coroutine != co || vo_pending_expirations ||
        vo_invalidating_subtree || co->outcome || co->cancel_requested ||
        vo_active_runtime->coroutine_fatal) return 0;
    co->owners = vo_owners; co->frames = vo_exception_frames;
    co->pending = vo_pending_exception; co->caught = vo_catch_context;
#ifdef VO4_RUNTIME_VALIDATE
    co->roots.owners = co->owners;
    co->roots.next = vo_debug_suspended_owner_stacks;
    vo_debug_suspended_owner_stacks = &co->roots;
#endif
    vo_owners = NULL; vo_exception_frames = NULL;
    vo_pending_exception = NULL; vo_catch_context = NULL;
    co->phase = VO_CO_SUSPENDED;
    vo_active_runtime->running_coroutine = NULL;
    return 1;
}
static int vo_co_complete(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime || co->phase != VO_CO_RUNNING ||
        vo_active_runtime->running_coroutine != co || co->boundary ||
        (!co->outcome && (co->cancel_requested || vo_active_runtime->coroutine_fatal)) ||
        !vo_co_clear_runtime()) return 0;
    co->phase = VO_CO_FINISHING;
    return 1;
}
static int vo_co_finish(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime || co->phase != VO_CO_FINISHING ||
        vo_active_runtime->running_coroutine != co || !vo_co_clear_runtime()) return 0;
    vo_active_runtime->running_coroutine = NULL;
    co->phase = VO_CO_FINISHED;
    return 1;
}
static int vo_co_retire(VoCoroutineState *co) {
    if (!co || co->runtime != vo_active_runtime || co->phase != VO_CO_FINISHED ||
        vo_active_runtime->running_coroutine == co) return 0;
    VoCoroutineState **link = &vo_active_runtime->coroutines;
    while (*link && *link != co) link = &(*link)->next;
    if (!*link) return 0;
    *link = co->next;
    co->next = NULL;
    co->phase = VO_CO_RETIRED;
    return 1;
}
static VoCoroutineState *vo_co_fatal_peer(void) {
    if (!vo_active_runtime->coroutine_fatal || vo_active_runtime->running_coroutine) return NULL;
    for (VoCoroutineState *co = vo_active_runtime->coroutines; co; co = co->next)
        if (co->phase == VO_CO_READY || co->phase == VO_CO_SUSPENDED) return co;
    return NULL;
}
#endif

#ifdef VO4_RUNTIME_VALIDATE
static VoObject *vo_payload(VoAllocation *allocation);
static void vo_validate_runtime(int stable_state);
static void vo_debug_fail(const char *message) {
    fprintf(stderr, "VO4 runtime invariant failed: %s\n", message);
    abort();
}
static void vo_debug_require(int condition, const char *message) {
    if (!condition)
        vo_debug_fail(message);
}
static int vo_debug_has_allocation(const VoAllocation *candidate) {
    size_t steps = 0;
    for (VoAllocation *node = vo_debug_allocations; node; node = node->links.debug_next) {
        if (node == candidate)
            return 1;
        if (++steps > vo_debug_live_allocations)
            return 0;
    }
    return 0;
}
static int vo_debug_has_object(const VoObject *candidate) {
    size_t steps = 0;
    for (VoAllocation *node = vo_debug_allocations; node; node = node->links.debug_next) {
        if (vo_payload(node) == candidate)
            return 1;
        if (++steps > vo_debug_live_allocations)
            return 0;
    }
    return 0;
}
static int vo_debug_has_weak_control(const VoWeakControl *candidate) {
    size_t steps = 0;
    for (VoWeakControl *block = vo_debug_weak_controls; block; block = block->debug_next) {
        if (block == candidate)
            return 1;
        if (++steps > vo_debug_live_weak_controls)
            return 0;
    }
    return 0;
}
static void vo_debug_count_weak_reference(VoWeakControl *block) {
    if (!block)
        return;
    vo_debug_require(vo_debug_has_weak_control(block),
                     "weak reference points to an unregistered control block");
    if (block->debug_reference_count == SIZE_MAX)
        vo_debug_fail("weak reference census overflow");
    ++block->debug_reference_count;
}
static void vo_debug_register_allocation(VoAllocation *node) {
    node->links.debug_previous = NULL;
    node->links.debug_next = vo_debug_allocations;
    if (vo_debug_allocations)
        vo_debug_allocations->links.debug_previous = node;
    vo_debug_allocations = node;
    ++vo_debug_live_allocations;
}
static void vo_debug_unregister_allocation(VoAllocation *node) {
    if (node->links.debug_previous)
        node->links.debug_previous->links.debug_next = node->links.debug_next;
    else if (vo_debug_allocations == node)
        vo_debug_allocations = node->links.debug_next;
    else
        vo_debug_fail("object allocation missing from registry");
    if (node->links.debug_next)
        node->links.debug_next->links.debug_previous = node->links.debug_previous;
    if (!vo_debug_live_allocations)
        vo_debug_fail("object allocation count underflow");
    --vo_debug_live_allocations;
}
static void vo_debug_register_weak_control(VoWeakControl *block) {
    block->debug_invalidating = 0;
    block->debug_previous = NULL;
    block->debug_next = vo_debug_weak_controls;
    if (vo_debug_weak_controls)
        vo_debug_weak_controls->debug_previous = block;
    vo_debug_weak_controls = block;
    ++vo_debug_live_weak_controls;
}
static void vo_debug_unregister_weak_control(VoWeakControl *block) {
    if (block->debug_previous)
        block->debug_previous->debug_next = block->debug_next;
    else if (vo_debug_weak_controls == block)
        vo_debug_weak_controls = block->debug_next;
    else
        vo_debug_fail("weak control block missing from registry");
    if (block->debug_next)
        block->debug_next->debug_previous = block->debug_previous;
    if (!vo_debug_live_weak_controls)
        vo_debug_fail("weak control block count underflow");
    --vo_debug_live_weak_controls;
}
#endif

typedef struct VoOwner {
    struct VoOwner *previous;
    struct VoOwner *static_next;
    VoObject *volatile object;
    VoWeakControl *volatile *weak_slot;
    void (*end_observation)(VoObject *, struct VoOwner *);
    struct VoOwner *iterator_next, **iterator_previous;
    size_t *iterator_position;
    volatile int source_state;
    VoString *text_slot;
    void *value_slot;
    void (*drop_value)(void *);
    void (*visit_value)(void *, VoWeakReferenceVisitor);
} VoOwner;

typedef struct VoCatchContext {
    VoExceptionRecord *record;
    struct VoCatchContext *previous;
#ifdef VO4_TASKS
    VoAwaitTrace awaits;
#endif
} VoCatchContext;
typedef struct VoExceptionFrame {
    jmp_buf target;
    int trace_only;
    unsigned finally_depth;
    struct VoExceptionFrame *previous;
    const VoTraceFunction *function;
    const volatile int *line;
#ifdef VO4_LIBRARY_RUNTIME
    int catches_oom;
#endif
    VoOwner *cleanup_boundary;
    VoCatchContext *catch_context;
} VoExceptionFrame;

static void vo_weak_release(VoWeakControl *block);

static void vo_weak_entries_invalidate(VoWeakControl *block);

static void vo_string_release(VoString *text);

static void vo_cleanup_and_exit(void);

static void vo_cleanup_statics(void);

static VoAllocation *vo_allocation(VoObject *object) {
    return (VoAllocation *)object - 1;
}

static VoObject *vo_payload(VoAllocation *allocation) {
    return (VoObject *)(allocation + 1);
}

static VoObject *vo_allocate_object(const VoTypeInfo *type) {
    VoAllocation *allocation;
    VoObject *object;
    if (type->size > SIZE_MAX - sizeof(*allocation))
        return NULL;
    allocation = calloc(1, sizeof(*allocation) + type->size);
    if (!allocation)
        return NULL;
    object = vo_payload(allocation);
    object->type = type;
    #ifdef VO4_RUNTIME_VALIDATE
    vo_debug_register_allocation(allocation);
    #endif
    return object;
}

static void vo_link_child(VoObject *parent, VoObject *child) {
    VoAllocation *owner = vo_allocation(parent);
    VoAllocation *node = vo_allocation(child);
    node->links.parent = owner;
    node->links.next = owner->links.first_child;
    if (node->links.next)
        node->links.next->links.previous = node;
    owner->links.first_child = node;
}

static void vo_unlink(VoAllocation *node) {
    if (node->links.previous)
        node->links.previous->links.next = node->links.next;
    else if (node->links.parent)
        node->links.parent->links.first_child = node->links.next;
    if (node->links.next)
        node->links.next->links.previous = node->links.previous;
    node->links.parent = node->links.previous = node->links.next = NULL;
}

/* Expiration queues owned subtrees until the active traversal has finished. */
static void vo_schedule_expired_subtree(VoObject *object) {
    VoAllocation *node = vo_allocation(object);
    if (!node->links.pending) {
        node->links.pending = 1;
        node->links.pending_next = vo_pending_expirations;
        vo_pending_expirations = node;
    }
}

static void vo_invalidate_subtree_nodes(VoAllocation *root) {
    VoAllocation *node = root;
    vo_invalidating_subtree = 1;
    for (;;) {
        VoObject *object = vo_payload(node);
        if (object->weak_block) {
            VoWeakControl *block = object->weak_block;
            object->weak_block = NULL;
            block->object = NULL;
            if (block->source_iterators) {
                --vo_active_runtime->iterated_sources;
                block->source_iterators = NULL;
            }
            vo_weak_entries_invalidate(block);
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
    vo_invalidating_subtree = 0;
}

static void vo_reclaim_subtree(VoAllocation *root) {
    VoAllocation *node = root;
    for (;;) {
        VoAllocation *parent;
        VoObject *object;
        int last;
        if (node->links.first_child) {
            node = node->links.first_child;
            continue;
        }
        parent = node->links.parent;
        last = node == root;
        object = vo_payload(node);
        vo_unlink(node);
        for (const VoTypeInfo *type = object->type; type; type = type->base_type)
            if (type->release_fields)
                type->release_fields(object);
        #ifdef VO4_RUNTIME_VALIDATE
        vo_debug_unregister_allocation(node);
        #endif
        free(node);
        if (last)
            return;
        node = parent;
    }
}

static void vo_detach_pending_expirations(VoAllocation *current, VoAllocation **ready) {
    /* Keep an active root separate from any queued ancestor before reclaiming it. */
    for (VoAllocation *node = current->links.parent; node; node = node->links.parent) {
        if (node->links.pending) {
            vo_unlink(current);
            break;
        }
    }
    while (vo_pending_expirations) {
        VoAllocation *node = vo_pending_expirations;
        vo_pending_expirations = node->links.pending_next;
        if (node == current) {
            node->links.pending = 0;
            node->links.pending_next = NULL;
            continue;
        }
        vo_unlink(node);
        node->links.pending_next = *ready;
        *ready = node;
    }
}

static void vo_invalidate_subtree(VoAllocation *root) {
    VoAllocation *ready = NULL;
    vo_invalidate_subtree_nodes(root);
    vo_detach_pending_expirations(root, &ready);
    while (ready) {
        VoAllocation *node = ready;
        ready = node->links.pending_next;
        node->links.pending = 0;
        node->links.pending_next = NULL;
        vo_invalidate_subtree_nodes(node);
        vo_detach_pending_expirations(node, &ready);
        vo_reclaim_subtree(node);
    }
}

static void vo_destroy_subtree(VoObject *object) {
    /* Weak-entry expiry can drop managed values inline. Keep ownership links
       intact until the active invalidation walk is done. */
    if (vo_invalidating_subtree) {
        vo_schedule_expired_subtree(object);
        return;
    }
    VoAllocation *root = vo_allocation(object);
    #ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(0);
    #endif
    vo_invalidate_subtree(root);
    #ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(0);
    #endif
    vo_reclaim_subtree(root);
    #ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(0);
    #endif
}

/* A detected broken cleanup contract cannot safely invoke user code,
   allocator hooks, formatted output, or process exit handlers. */
static void vo_release_write(const char *message, size_t length);
static void vo_emergency_stop(const char *message, size_t length) {
    vo_release_write(message, length);
    _Exit(125);
}
#define VO4_STOP(reason) vo_emergency_stop("VO4 emergency stop: " reason "\n", sizeof("VO4 emergency stop: " reason "\n") - 1)

static void vo_require_cleanup_state(void) {
    if (vo_invalidating_subtree || vo_pending_expirations)
        VO4_STOP("incomplete ownership invalidation");
}

/* Check a readable chain before releasing anything. A missing boundary
   or a cycle must not trigger a second destruction of the same object. */
static void vo_check_owners(VoOwner *head, VoOwner *boundary, int statics) {
    VoOwner *slow = head;
    while (head != boundary) {
        if (!head) VO4_STOP("missing cleanup boundary");
        head = statics ? head->static_next : head->previous;
        if (head == boundary) break;
        if (!head) VO4_STOP("missing cleanup boundary");
        head = statics ? head->static_next : head->previous;
        slow = statics ? slow->static_next : slow->previous;
        if (head == slow) VO4_STOP("cyclic ownership chain");
    }
}
static void vo_release_owner(void) {
    VoOwner *owner = vo_owners;
    if (!owner || owner == owner->previous) VO4_STOP("invalid owner release");
    VoObject *object = owner->object;
    vo_owners = owner->previous;
    if (owner->drop_value) {
        owner->drop_value(owner->value_slot);
        return;
    }
    if (owner->text_slot) {
        vo_string_release(owner->text_slot);
        return;
    }
    if (owner->weak_slot) {
        VoWeakControl *weak = *owner->weak_slot;
        if (owner->end_observation && weak && weak->object)
            owner->end_observation(weak->object, owner);
        vo_weak_release(weak);
        return;
    }
    vo_destroy_subtree(object);
}

static void vo_heap_frame_drop(void *slot) {
    void **frame = slot;
    free(*frame);
    *frame = NULL;
}

static void vo_cleanup_to(VoOwner *boundary) {
    if (vo_owners != boundary && (!vo_owners || vo_owners->previous != boundary))
        vo_check_owners(vo_owners, boundary, 0);
    while (vo_owners != boundary)
        vo_release_owner();
}

static void vo_exception_record_drop(void *slot) {
    VoExceptionRecord **record = slot;
    if (!*record)
        return;
#ifdef VO4_TASKS
    /* Release long shared histories without growing the native stack. */
    for (;;) {
        VoExceptionRecord *current = *record;
        if (current->permanent || current->extra_references) {
            if (!current->permanent) --current->extra_references;
            *record = NULL;
            return;
        }
        if (!current->origin) break;
        *record = current->origin;
        if (current->pooled) {
            VoEmergencyAwait *node = (VoEmergencyAwait *)current;
            node->link = vo_active_runtime->await_free;
            vo_active_runtime->await_free = node;
            --vo_active_runtime->await_live;
        } else free(current);
    }
#endif
    if ((*record)->emergency_message) {
        **record = (VoExceptionRecord){0};
        *record = NULL;
        return;
    }
    if ((*record)->drop_payload)
        (*record)->drop_payload((*record)->payload);
    free((*record)->payload);
    free(*record);
    *record = NULL;
}

#ifdef VO4_INTERNAL_COROUTINE_STATE
static void vo_require_stack(VoCoroutineState *co) {
    if (!co || !co->boundary) VO4_STOP("unprotected coroutine stack");
    if (co->runtime != vo_active_runtime || co->phase != VO_CO_RUNNING)
        VO4_STOP("invalid coroutine state");
}
#endif
static void vo_check_frames(void) {
    VoExceptionFrame *slow = vo_exception_frames, *last = NULL;
    for (VoExceptionFrame *frame = slow; frame; frame = frame->previous) {
        last = frame;
        if (frame->previous) {
            frame = frame->previous;
            last = frame;
            slow = slow->previous;
            if (frame->previous == slow) VO4_STOP("cyclic exception frames");
        }
    }
#ifdef VO4_INTERNAL_COROUTINE_STATE
    VoCoroutineState *co = vo_active_runtime->running_coroutine;
    if (co) {
        vo_require_stack(co);
        if (last != co->boundary) VO4_STOP("missing coroutine boundary");
    }
#else
    (void)last;
#endif
}
static void vo_exception_frame_push(VoExceptionFrame *frame, VoOwner *boundary) {
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (vo_active_runtime->running_coroutine)
        vo_require_stack(vo_active_runtime->running_coroutine);
#endif
    frame->finally_depth = vo_finally_depth;
    frame->trace_only = 0;
    frame->function = NULL;
    frame->line = NULL;
#ifdef VO4_LIBRARY_RUNTIME
    frame->catches_oom = 0;
#endif
    frame->previous = vo_exception_frames;
    frame->cleanup_boundary = boundary;
    frame->catch_context = vo_catch_context;
    vo_exception_frames = frame;
}

static void vo_exception_frame_pop(VoExceptionFrame *frame) {
    if (!frame || vo_exception_frames != frame) VO4_STOP("exception frame mismatch");
    vo_exception_frames = frame->previous;
    vo_catch_context = frame->catch_context;
}

static void vo_exception_track(VoOwner *owner, VoExceptionRecord **record) {
    *owner = (VoOwner){.previous = vo_owners, .value_slot = record,
                       .drop_value = vo_exception_record_drop};
    vo_owners = owner;
}

static void vo_exception_untrack(VoOwner *owner) {
    if (!owner || vo_owners != owner) VO4_STOP("owner mismatch");
    vo_owners = owner->previous;
}

static VoExceptionRecord *vo_exception_take_pending(void) {
    VoExceptionRecord *record = vo_pending_exception;
    vo_pending_exception = NULL;
    return record;
}

static int vo_exception_matches(const VoExceptionRecord *record, unsigned type) {
    return record && record->type == type;
}

static void vo_exception_forward(void);
static void vo_exception_jump(void) {
    vo_require_cleanup_state();
    vo_check_frames();
    VoExceptionFrame *frame = vo_exception_frames;
    if (!frame) {
        fputs("VO4 exception raised without a handler\n", stderr);
        vo_exception_record_drop(&vo_pending_exception);
        vo_cleanup_and_exit();
    }
    vo_cleanup_to(frame->cleanup_boundary);
    vo_catch_context = frame->catch_context;
    vo_finally_depth = frame->finally_depth;
    if (frame->trace_only) {
        vo_exception_frame_pop(frame);
        vo_exception_forward();
        abort();
    }
    longjmp(frame->target, 1);
}

/* Size the single record allocation from live frames, never the requested maximum. */
static size_t vo_throw_storage_size(void) {
    vo_check_frames();
    size_t count = 0, limit = vo_active_runtime->trace_limits.frames;
    size_t capacity = (SIZE_MAX - sizeof(VoThrownException)) / sizeof(VoTraceEntry);
    if (limit > capacity) limit = capacity;
    for (VoExceptionFrame *frame = vo_exception_frames; frame && count < limit; frame = frame->previous)
        if (frame->function) ++count;
    return sizeof(VoThrownException) + count * sizeof(VoTraceEntry);
}
static void vo_capture_trace(VoThrownException *storage, size_t bytes) {
    VoThrowTrace *trace = &storage->trace;
    size_t capacity = (bytes - sizeof(*storage)) / sizeof(VoTraceEntry);
    *trace = (VoThrowTrace){.entries = storage->entries};
    if (!vo_active_runtime->trace_limits.frames) return;
    for (VoExceptionFrame *frame = vo_exception_frames; frame; frame = frame->previous) {
        if (!frame->function) continue;
        if (trace->count == capacity) {
            trace->truncated = 1;
            break;
        }
        trace->entries[trace->count++] = (VoTraceEntry){frame->function, *frame->line};
    }
}
static volatile unsigned vo_debug_exception_breakpoint_sink;
static void vo_debug_exception_breakpoint(void) {
    vo_debug_exception_breakpoint_sink++;
}
static void vo_debug_exception_hook(VoExceptionRecord *record, int with_awaits) {
    if (getenv("VO4_DEBUG_EXCEPTION_MARKER")) {
        const char *name = record->name ? record->name : "";
        const char *path = record->path ? record->path : "";
        size_t message_length = record->debug_message ? record->debug_message_length : 0;
        char await_text[4096];
        size_t await_length = 0;
        await_text[0] = '\0';
#ifdef VO4_TASKS
        if (with_awaits && vo_active_runtime && vo_active_runtime->running_coroutine) {
            VoAwaitTrace *awaits = &vo_active_runtime->running_coroutine->awaits;
            unsigned count = awaits->count <= 8 ? awaits->count : 0;
            int truncated = awaits->truncated || awaits->count > 8;
            for (unsigned i = 0; i < count && await_length + 1 < sizeof(await_text); ++i) {
                VoTraceEntry entry = awaits->entries[i];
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
        static const char runtime_token[] = "\n__VO4_DEBUG_EXCEPTION_TRACE__\n";
        const VoThrowTrace *runtime_trace = record->trace;
        if (runtime_trace) {
            for (unsigned i = 0; i < runtime_trace->count &&
                                 runtime_length + 1 < sizeof(runtime_text); ++i) {
                VoTraceEntry entry = runtime_trace->entries[i];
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
        fprintf(stderr, "\n__VO4_DEBUG_EXCEPTION_BEGIN__\n%s\n%s\n%d\n%llu\n",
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
        fputs("\n__VO4_DEBUG_EXCEPTION_END__\n", stderr);
        fflush(stderr);
    }
    vo_debug_exception_breakpoint();
}
static void vo_print_trace(const VoExceptionRecord *record) {
    const VoThrowTrace *trace = record->trace;
    if (!trace) return;
    for (unsigned i = 0; i < trace->count; ++i) {
        VoTraceEntry entry = trace->entries[i];
        fprintf(stderr, "  at %s (%s:%d)\n", entry.function->name, entry.function->path, entry.line);
    }
    if (trace->truncated) fputs("  ... older frames omitted\n", stderr);
}
#ifdef VO4_TASKS
#define vo_await_trace (vo_active_runtime->running_coroutine->awaits)
static void vo_print_awaits(const VoAwaitTrace *trace, VoExceptionRecord *record) {
    size_t local = sizeof(trace->entries) / sizeof(trace->entries[0]);
    /* Only one coroutine runs in this runtime. Thread the retained sites
       oldest first without allocating, recursing or changing their owners. */
    VoEmergencyAwait *next = NULL;
    for (VoExceptionRecord *p = record; p->pooled; p = p->origin) {
        VoEmergencyAwait *node = (VoEmergencyAwait *)p;
        node->link = next;
        next = node;
    }
    for (unsigned i = 0; i < trace->count; ++i) {
        VoTraceEntry entry;
        if (i < local) entry = trace->entries[i];
        else if (next) { entry = next->site; next = next->link; }
        else entry = ((const VoAwaitDelivery *)record)->extra[i - local];
        fprintf(stderr, "  awaited by %s (%s:%d)\n", entry.function->name, entry.function->path, entry.line);
    }
    if (trace->truncated) fputs("  ... later awaits omitted\n", stderr);
}
#endif
static void vo_exception_raise_record(VoExceptionRecord *record) {
#ifdef VO4_TASKS
    vo_await_trace.count = 0;
    vo_await_trace.truncated = 0;
#endif
    vo_pending_exception = record;
    vo_exception_jump();
}

/* No heap allocation, formatting or trace capture on the emergency path. */
static void vo_out_of_memory(const char *message) {
    VoRuntimeState *runtime = vo_active_runtime;
    VoExceptionFrame *frame = vo_exception_frames;
#ifdef VO4_LIBRARY_RUNTIME
    /* An unhandled allocation failure must poison the export context even
       if the very first release blocks before reaching the ABI boundary. */
    while (frame && !frame->catches_oom) frame = frame->previous;
#endif
    if (!frame) {
        fputs(message, stderr);
        vo_cleanup_and_exit();
    }
    for (size_t i = 0; i < sizeof(runtime->emergency) / sizeof(runtime->emergency[0]); ++i) {
        VoExceptionRecord *record = &runtime->emergency[i];
        if (record->emergency_message) continue;
        *record = (VoExceptionRecord){.type = VO4_OOM_TYPE, .name = "OutOfMemoryException",
                                     .path = "<runtime>", .emergency_message = message};
        vo_exception_raise_record(record);
        abort();
    }
    fputs("VO4 emergency exception storage exhausted\n", stderr);
    vo_cleanup_and_exit();
}
static void vo_report_uncaught(void) {
    if (vo_pending_exception->emergency_message)
        fputs(vo_pending_exception->emergency_message, stderr);
    else
        fprintf(stderr, "VO4 uncaught exception '%s' at %s:%d\n",
                vo_pending_exception->name, vo_pending_exception->path, vo_pending_exception->line);
    if (vo_pending_exception->debug_message_length && vo_pending_exception->debug_message)
        fprintf(stderr, "  message: %.*s\n", (int)vo_pending_exception->debug_message_length,
                vo_pending_exception->debug_message);
    vo_print_trace(vo_pending_exception);
#ifdef VO4_TASKS
    vo_print_awaits(&vo_await_trace, vo_pending_exception);
#endif
}
/* A control jump carries no exception record. An ordinary exception raised
   inside a finalizer can still be caught locally during a control jump. */
static int vo_control_unwinding(void) {
#ifdef VO4_INTERNAL_COROUTINE_STATE
    VoCoroutineState *co = vo_active_runtime->running_coroutine;
    return co && co->outcome;
#else
    return vo_active_runtime->fatal_unwinding;
#endif
}
static int vo_fatal_unwinding(void) {
#ifdef VO4_INTERNAL_COROUTINE_STATE
    return vo_active_runtime->coroutine_fatal;
#else
    return vo_active_runtime->fatal_unwinding;
#endif
}
/* Keep secondary reporting bounded without allocating exception records. */
static int vo_report_secondary(void) {
    if (!vo_fatal_unwinding()) return 1;
    uint8_t *count = &vo_active_runtime->fatal_secondary_count;
    if (*count < 8) { ++*count; return 1; }
    if (*count == 8) {
        ++*count;
        fputs("VO4 further secondary failures omitted\n", stderr);
    }
    return 0;
}
static void vo_finish_fatal(void);
#ifdef VO4_INTERNAL_COROUTINE_STATE
static void vo_co_unwind(int outcome) {
    VoCoroutineState *co = vo_active_runtime->running_coroutine;
    vo_require_stack(co);
    vo_require_cleanup_state();
    vo_check_frames();
    if (outcome == VO_CO_FATAL) {
        int secondary = vo_active_runtime->coroutine_fatal;
        vo_active_runtime->coroutine_fatal = 1;
        if (secondary && vo_report_secondary())
            fputs("VO4 secondary fatal failure during cleanup\n", stderr);
        if (co->outcome == VO_CO_CANCELLED && vo_report_secondary())
            fputs("VO4 fatal failure during cancellation\n", stderr);
    }
    co->outcome = vo_active_runtime->coroutine_fatal ? VO_CO_FATAL : outcome;
    vo_exception_record_drop(&vo_pending_exception);
    vo_exception_jump();
}
#ifdef VO4_ISOLATES
static int vo_isolate_stopping(void);
#endif
static void vo_co_checkpoint(void) {
    VoCoroutineState *co = vo_active_runtime->running_coroutine;
    vo_require_stack(co);
#ifdef VO4_ISOLATES
    if (!co->outcome && vo_isolate_stopping()) vo_co_unwind(VO_CO_CANCELLED);
#endif
    if (!co->outcome && (vo_active_runtime->coroutine_fatal || co->cancel_requested))
        vo_co_unwind(VO_CO_CANCELLED);
}
static int vo_co_run(int (*entry)(void), int *result) {
    VoCoroutineState *co = vo_active_runtime->running_coroutine;
    VoExceptionFrame boundary;
    if (!co || co->runtime != vo_active_runtime || co->phase != VO_CO_RUNNING ||
        co->boundary || !vo_co_clear_runtime()) VO4_STOP("invalid coroutine entry");
    co->boundary = &boundary;
    vo_exception_frame_push(&boundary, NULL);
    if (setjmp(boundary.target) == 0) {
        vo_co_checkpoint();
        *result = entry();
        vo_exception_frame_pop(&boundary);
        co->boundary = NULL;
        return VO_CO_NORMAL;
    }
    vo_exception_frame_pop(&boundary);
    co->boundary = NULL;
#ifdef VO4_TASKS
    if (vo_pending_exception && co->retain_error) {
        co->error = vo_exception_take_pending();
        return VO_CO_NORMAL;
    }
#endif
    if (vo_pending_exception) {
        vo_report_uncaught();
        vo_exception_record_drop(&vo_pending_exception);
        vo_active_runtime->coroutine_fatal = 1;
        co->outcome = VO_CO_FATAL;
    }
    if (!co->outcome) abort();
    return co->outcome;
}
static int vo_co_shutdown(void) {
    if (vo_active_runtime->coroutines || vo_active_runtime->running_coroutine ||
        !vo_co_clear_runtime() || vo_static_cleanup_done) return 0;
    vo_cleanup_statics();
    return 1;
}
#endif
static void vo_exception_finally_failure(VoExceptionRecord **saved) {
    VoExceptionRecord *secondary = vo_exception_take_pending();
    if (!secondary) {
        if (!vo_control_unwinding()) abort();
        if (*saved && vo_fatal_unwinding() && vo_report_secondary())
            fprintf(stderr, "VO4 exception superseded by fatal failure: %s\n", (*saved)->name);
        vo_exception_record_drop(saved);
        return;
    }
    if (vo_report_secondary())
        fprintf(stderr, "VO4 secondary exception in finally: %s\n", secondary->name);
    vo_exception_record_drop(&secondary);
}
static void vo_exception_rethrow(void) {
    VoExceptionRecord *record;
    if (!vo_catch_context || !vo_catch_context->record) {
        fputs("VO4 rethrow outside catch\n", stderr);
        vo_cleanup_and_exit();
    }
    record = vo_catch_context->record;
    for (VoOwner *owner = vo_owners; owner; owner = owner->previous)
        if (owner->drop_value == vo_exception_record_drop &&
            *(VoExceptionRecord **)owner->value_slot == record) {
            *(VoExceptionRecord **)owner->value_slot = NULL;
            break;
        }
#ifdef VO4_TASKS
    vo_await_trace = vo_catch_context->awaits;
#endif
    vo_pending_exception = record;
    vo_exception_jump();
}

static void vo_exception_forward(void) {
    VoExceptionFrame *frame = vo_exception_frames;
    if (!vo_pending_exception && vo_control_unwinding()) {
        if (frame) vo_exception_jump();
        vo_finish_fatal();
    }
    if (!vo_pending_exception) {
        fputs("VO4 missing pending exception\n", stderr);
        vo_cleanup_and_exit();
    }
    if (!frame) {
        vo_report_uncaught();
        vo_exception_record_drop(&vo_pending_exception);
        vo_cleanup_and_exit();
    }
    vo_exception_jump();
}

static void vo_cleanup_and_exit(void) {
    vo_require_cleanup_state();
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (vo_active_runtime->running_coroutine) vo_co_unwind(VO_CO_FATAL);
    vo_check_frames();
    if (vo_active_runtime->coroutines || vo_exception_frames) VO4_STOP("fatal outside coroutine boundary");
#else
#ifdef VO4_LIBRARY_RUNTIME
    /* A release can block during the first frame unwind. Keep the context
       busy through that wait. Only user frames can handle another fault. */
    if (vo_active_runtime->fatal_cleanup_active && !vo_exception_frames)
        VO4_STOP("recursive library cleanup");
    if (vo_active_runtime->fatal_boundary) vo_active_runtime->fatal_cleanup_active = 1;
#endif
    if (vo_exception_frames) {
        vo_check_frames();
        if (vo_active_runtime->fatal_unwinding && vo_report_secondary())
            fputs("VO4 secondary fatal failure during cleanup\n", stderr);
        vo_active_runtime->fatal_unwinding = 1;
        vo_exception_record_drop(&vo_pending_exception);
        vo_exception_jump();
    }
#endif
    vo_finish_fatal();
}
/* Only the outer boundary may drain statics and poison a library context. */
static void vo_finish_fatal(void) {
    vo_require_cleanup_state();
    vo_cleanup_to(NULL);
    vo_cleanup_statics();
#ifdef VO4_LIBRARY_RUNTIME
    if (vo_active_runtime->fatal_boundary) {
        vo_exception_record_drop(&vo_pending_exception);
        vo_exception_frames = NULL;
        vo_catch_context = NULL;
        vo_active_runtime->fatal_failed = 1;
        vo_active_runtime->fatal_cleanup_active = 0;
        longjmp(*vo_active_runtime->fatal_boundary, 1);
    }
#endif
    exit(EXIT_FAILURE);
}

static void vo_track_static_owner(VoOwner *owner, VoObject *object) {
    *owner = (VoOwner){.static_next = vo_static_owners, .object = object};
    vo_static_owners = owner;
}

static void vo_track_static_weak(VoOwner *owner, VoWeakControl **slot) {
    *owner = (VoOwner){.static_next = vo_static_owners, .weak_slot = slot};
    vo_static_owners = owner;
}

static void vo_track_static_text(VoOwner *owner, VoString *slot) {
    *owner = (VoOwner){.static_next = vo_static_owners, .text_slot = slot};
    vo_static_owners = owner;
}

static void vo_track_static_value(VoOwner *owner, void *slot, void (*drop)(void *),
                                   void (*visit)(void *, VoWeakReferenceVisitor)) {
    *owner = (VoOwner){.static_next = vo_static_owners, .value_slot = slot,
                       .drop_value = drop, .visit_value = visit};
    vo_static_owners = owner;
}

static void vo_cleanup_statics(void) {
    if (vo_static_cleanup_done)
        return;
    vo_check_owners(vo_static_owners, NULL, 1);
    vo_static_cleanup_done = 1;
    while (vo_static_owners) {
        VoOwner *owner = vo_static_owners;
        vo_static_owners = owner->static_next;
        if (owner->drop_value)
            owner->drop_value(owner->value_slot);
        else if (owner->text_slot)
            vo_string_release(owner->text_slot);
        else if (owner->weak_slot)
            vo_weak_release(*owner->weak_slot);
        else if (owner->object)
            vo_destroy_subtree(owner->object);
    }
}

static void vo_track_value(VoOwner *owner, void *slot, void (*drop)(void *),
                           void (*visit)(void *, VoWeakReferenceVisitor)) {
    *owner = (VoOwner){.previous = vo_owners, .value_slot = slot,
                       .drop_value = drop, .visit_value = visit};
    vo_owners = owner;
}

static void vo_native_array_drop(void *slot) { free(*(void **)slot); }

static void vo_track_owner(VoOwner *owner, VoObject *object) {
    *owner = (VoOwner){.previous = vo_owners, .object = object};
    vo_owners = owner;
}

static void vo_disarm_owner(VoOwner *owner) {
    if (!owner || vo_owners != owner) VO4_STOP("owner mismatch");
    vo_owners = owner->previous;
}

static void vo_disarm_owner_any(VoOwner *owner) {
    VoOwner **link = &vo_owners;
    while (*link && *link != owner)
        link = &(*link)->previous;
    if (!*link)
        abort();
    *link = owner->previous;
}

static void *vo_new_owner(VoOwner *owner, const VoTypeInfo *type) {
    VoObject *object = vo_allocate_object(type);
    if (!object) {
        vo_out_of_memory("VO4 object allocation failed\n");
    }
    vo_track_owner(owner, object);
    return object;
}

static int vo_weak_retain(VoWeakControl *block) {
    if (block->weak_count == UINT32_MAX)
        return 0;
    ++block->weak_count;
    return 1;
}

static VoWeakControl *vo_weak_acquire(VoObject *object) {
    VoWeakControl *block = object->weak_block;
    if (block)
        return vo_weak_retain(block) ? block : NULL;
    block = malloc(sizeof(*block));
    if (!block)
        return NULL;
    block->object = object;
    block->weak_count = 1;
    block->collection_entries = NULL;
    block->source_iterators = NULL;
    object->weak_block = block;
    #ifdef VO4_RUNTIME_VALIDATE
    vo_debug_register_weak_control(block);
    #endif
    return block;
}

static void vo_weak_release(VoWeakControl *block) {
    if (!block)
        return;
    if (!block->weak_count)
        abort();
    if (--block->weak_count)
        return;
    #ifdef VO4_RUNTIME_VALIDATE
    if (block->collection_entries)
        vo_debug_fail("weak block freed with linked collection entries");
    #endif
    if (block->object)
        block->object->weak_block = NULL;
    #ifdef VO4_RUNTIME_VALIDATE
    vo_debug_unregister_weak_control(block);
    #endif
    free(block);
}

static void vo_weak_failure(void) {
    vo_out_of_memory("VO4 weak handle acquisition failed\n");
}

static VoWeakControl *vo_weak_from_owner(VoObject *object) {
    if (!object)
        return NULL;
    VoWeakControl *block = vo_weak_acquire(object);
    if (!block)
        vo_weak_failure();
    return block;
}

static VoWeakControl *vo_weak_copy(VoWeakControl *block) {
    if (block && !vo_weak_retain(block))
        vo_weak_failure();
    return block;
}

static void vo_track_weak(VoOwner *entry, VoWeakControl *volatile *slot) {
    *entry = (VoOwner){.previous = vo_owners, .weak_slot = slot};
    vo_owners = entry;
}

static void vo_weak_replace(VoWeakControl *volatile *slot, VoWeakControl *owned) {
    VoWeakControl *previous = *slot;
    *slot = owned;
    vo_weak_release(previous);
}

static VoObject *vo_weak_target(VoWeakControl *block) {
    return block ? block->object : NULL;
}
