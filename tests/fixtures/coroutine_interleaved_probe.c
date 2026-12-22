#ifndef _WIN32
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1
#endif

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t live_blocks;
static void *live_pointers[1024];
/* Origin is the task running at initial allocation, not necessarily its current owner. */
static int live_origins[1024];
static int current_task = -1;
static unsigned allocation_attempts, fail_allocation;
#ifdef VO4_INTERNAL_COROUTINE_STATE
static int state_fatal_peer;
static int state_deny_allocations, state_throw_fault;
static const char *state_case;
static int state_mode(const char *name) {
    return state_case && strcmp(state_case, name) == 0;
}
#endif
#ifdef VO_PROBE_GENERATED_COORDINATED
static int generated_actual_fatal;
static int generated_fatal_armed;
static size_t generated_fatal_record_size;
#endif
#ifdef VO_PROBE_COORDINATED_FATAL
static int fatal_cleanup_started;
static unsigned fatal_cleanup_allocations;
#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
static unsigned finalizer_failure;
#endif
#endif

static int fail_this_allocation(int kind, size_t size) {
#ifndef VO_PROBE_GENERATED_COORDINATED
    (void)kind;
    (void)size;
#endif
    ++allocation_attempts;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (state_deny_allocations) return 1;
#endif
#ifdef VO_PROBE_COORDINATED_FATAL
    if (fatal_cleanup_started) {
        ++fatal_cleanup_allocations;
#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
        return finalizer_failure == UINT_MAX || fatal_cleanup_allocations == finalizer_failure;
#else
        return 1;
#endif
    }
#endif
    if (allocation_attempts == fail_allocation) {
#ifdef VO_PROBE_GENERATED_COORDINATED
        if (generated_fatal_armed) {
            if (kind != 1 || size != generated_fatal_record_size)
                abort();
            fprintf(stderr, "generated fatal injection hit: task=%d attempt=%u malloc-record-size=%zu\n",
                    current_task, allocation_attempts, size);
        }
#endif
        return 1;
    }
    return 0;
}

static size_t tracked_index(void *memory) {
    for (size_t i = 0; i < live_blocks; ++i)
        if (live_pointers[i] == memory)
            return i;
    fputs("allocation ledger received an unknown pointer\n", stderr);
    abort();
}

static void track_pointer(void *memory) {
    if (!memory)
        return;
    if (live_blocks == sizeof(live_pointers) / sizeof(live_pointers[0])) {
        free(memory);
        fputs("allocation ledger capacity exceeded\n", stderr);
        abort();
    }
    live_pointers[live_blocks] = memory;
#ifdef VO_PROBE_BREAK_GENERATED_ORIGIN
    live_origins[live_blocks] = current_task == 0 ? -1 : current_task;
#else
    live_origins[live_blocks] = current_task;
#endif
    ++live_blocks;
}

static void *tracked_malloc(size_t size) {
    if (fail_this_allocation(1, size))
        return NULL;
    void *result = malloc(size);
    track_pointer(result);
    return result;
}

static void *tracked_calloc(size_t count, size_t size) {
    if (fail_this_allocation(2, size))
        return NULL;
    void *result = calloc(count, size);
    track_pointer(result);
    return result;
}

static void *tracked_realloc(void *old, size_t size) {
    if (old && !size) {
        fputs("zero-size realloc is outside this probe\n", stderr);
        abort();
    }
    int was_null = old == NULL;
    size_t index = was_null ? 0 : tracked_index(old);
    if (fail_this_allocation(3, size))
        return NULL;
    void *result = realloc(old, size);
    if (result) {
        if (was_null)
            track_pointer(result);
        else
            live_pointers[index] = result;
    }
    return result;
}

static void tracked_free(void *memory) {
    if (memory) {
#ifdef VO_PROBE_BREAK_RELEASE
        static int skipped;
        if (!skipped) {
            skipped = 1;
            return;
        }
#endif
        size_t index = tracked_index(memory);
        --live_blocks;
        live_pointers[index] = live_pointers[live_blocks];
        live_origins[index] = live_origins[live_blocks];
        free(memory);
    }
}

#define malloc tracked_malloc
#define calloc tracked_calloc
#define realloc tracked_realloc
#define free tracked_free
#define main vo_generated_program_main
#include "program.c"
#undef main
#undef free
#undef realloc
#undef calloc
#undef malloc

#define main vo_platform_probe_main
#include "coroutine_platform_probe.c"
#undef main

typedef struct ExecutionState {
    VoOwner *owners;
    VoExceptionFrame *frames;
    VoExceptionRecord *pending;
    VoCatchContext *caught;
} ExecutionState;

typedef struct Task {
    ExecutionState state;
    int yields;
    int completed;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    VoCoroutineState coroutine;
#endif
#ifdef VO4_RUNTIME_VALIDATE
    VoDebugOwnerStack roots;
    int roots_registered;
#endif
#ifdef _WIN32
    void *fiber;
#else
    Context context;
    void *mapping;
    void *bottom;
    size_t mapping_size;
#endif
} Task;

static Task tasks[2];

static void report_suspended_allocations(void) {
    if (live_blocks)
        fprintf(stderr, "suspended allocations at exit: %zu\n", live_blocks);
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (state_fatal_peer) {
        size_t peer = 0;
        for (size_t i = 0; i < live_blocks; ++i)
            peer += live_origins[i] == 0;
        fprintf(stderr, "task 0 coroutine at exit: yields=%d completed=%d suspended=%d\n",
                tasks[0].yields, tasks[0].completed,
                tasks[0].coroutine.phase == VO_CO_SUSPENDED);
        fprintf(stderr, "suspended task 0 origin allocations at exit: %zu\n", peer);
    }
#endif
#ifdef VO_PROBE_GENERATED_COORDINATED
    if (generated_actual_fatal) {
        size_t peer = 0;
        for (size_t i = 0; i < live_blocks; ++i)
            peer += live_origins[i] == 0;
        fprintf(stderr, "suspended task 0 at exit: yields=%d completed=%d caught=%d\n",
                tasks[0].yields, tasks[0].completed, tasks[0].state.caught != NULL);
        fprintf(stderr, "suspended task 0 origin allocations at exit: %zu\n", peer);
    }
#endif
}

#ifdef VO_PROBE_GENERATED_COORDINATED
#include "coroutine_generated_tasks_probe.h"
#endif
#ifdef _WIN32
static void *scheduler_fiber;
#endif

static ExecutionState current_state(void) {
    ExecutionState result = {vo_owners, vo_exception_frames, vo_pending_exception, vo_catch_context};
    return result;
}

static void install_state(ExecutionState state) {
    vo_owners = state.owners;
    vo_exception_frames = state.frames;
    vo_pending_exception = state.pending;
    vo_catch_context = state.caught;
}

static int state_equal(ExecutionState left, ExecutionState right) {
    return left.owners == right.owners && left.frames == right.frames &&
           left.pending == right.pending && left.caught == right.caught;
}

static int state_empty(ExecutionState state) {
    ExecutionState empty = {0};
    return state_equal(state, empty);
}

int64_t vo_probe_task_id(void) {
    return current_task;
}

#ifdef VO_CO_TEST_RELEASE_STATUS
static void *state_handles[2];
static unsigned state_opened[2], state_closed[2];
static unsigned state_inner[2], state_outer[2];

/* Console formatting now allocates. Arm after formatting so the fault
   still targets exception storage, not the output that precedes it. */
void vo_state_arm_throw(void) {
    if (!state_throw_fault) return;
    state_deny_allocations = state_mode("persistent");
    fail_allocation = allocation_attempts + (unsigned)state_throw_fault;
    state_throw_fault = 0;
}

int64_t vo_state_finalizer(void) {
    puts("inner finally");
    if (++state_inner[current_task] != 1 || state_closed[current_task]) abort();
    VoCoroutineState *co = &tasks[current_task].coroutine;
    if (co->outcome && vo_co_park(co)) abort();
    if (current_task != 0) return 0;
    if (state_mode("pending")) vo_probe_suspend();
    if (state_mode("cleanup-oom") || state_mode("pending-oom"))
        fail_allocation = allocation_attempts + 1;
    return state_mode("secondary") || state_mode("cleanup-oom") ||
           state_mode("pending-oom") || state_mode("fatal-secondary") || state_mode("persistent");
}

void vo_state_expired(int64_t expired) {
    puts("task finally");
    if (!expired || state_inner[current_task] != 1 || state_closed[current_task] ||
        ++state_outer[current_task] != 1) abort();
}

void *vo_state_open(void) {
    if (current_task < 0 || current_task > 1 || state_handles[current_task])
        abort();
    void *handle = tracked_malloc(1);
    if (!handle) abort();
    state_handles[current_task] = handle;
    ++state_opened[current_task];
    return handle;
}

int vo_state_release(void *handle) {
    if (current_task < 0 || current_task > 1 || !handle ||
        state_handles[current_task] != handle || ++state_closed[current_task] != 1)
        abort();
    state_handles[current_task] = NULL;
    tracked_free(handle);
    return current_task == 0 ? 1 : 0;
}
#endif

static void yield_to_scheduler(int final) {
#ifdef _WIN32
    (void)final;
    SwitchToFiber(scheduler_fiber);
#else
    switch_context(&tasks[current_task].context, &root, root_bottom, root_size, final);
#endif
}

void vo_probe_suspend(void) {
    Task *task = &tasks[current_task];
#ifdef VO_PROBE_EXPLICIT_PROPAGATION
    if (!vo_owners || vo_exception_frames || vo_pending_exception || vo_catch_context ||
        vo_pending_expirations || vo_invalidating_subtree || task->yields > 1) {
#else
    if (!vo_owners || !vo_exception_frames || vo_pending_exception ||
        vo_pending_expirations || vo_invalidating_subtree ||
        (task->yields == 0 && vo_catch_context) ||
        (task->yields == 1 && !vo_catch_context
#ifdef VO4_INTERNAL_COROUTINE_STATE
         && !state_mode("pending")
#endif
        ) || task->yields > 1) {
#endif
        fputs("unexpected state at task suspension\n", stderr);
        abort();
    }
    task->state = current_state();
    ++task->yields;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    VoAllocation pending = {0};
    vo_pending_expirations = &pending;
    if (vo_co_park(&task->coroutine)) abort();
    vo_pending_expirations = NULL;
    vo_invalidating_subtree = 1;
    if (vo_co_park(&task->coroutine)) abort();
    vo_invalidating_subtree = 0;
    if (vo_co_enter(&tasks[1 - current_task].coroutine) ||
        vo_co_complete(&task->coroutine) ||
        vo_co_enter(&task->coroutine) || vo_co_retire(&task->coroutine) ||
        !vo_co_park(&task->coroutine) || vo_co_park(&task->coroutine) ||
        vo_co_retire(&task->coroutine))
        abort();
#else
#ifdef VO4_RUNTIME_VALIDATE
#ifndef VO_PROBE_OMIT_SUSPENDED_ROOTS
    if (task->roots_registered)
        abort();
    task->roots.owners = task->state.owners;
    task->roots.next = vo_debug_suspended_owner_stacks;
    vo_debug_suspended_owner_stacks = &task->roots;
    task->roots_registered = 1;
#endif
#endif
    install_state((ExecutionState){0});
#endif
    yield_to_scheduler(0);
    if (!state_equal(current_state(), task->state)) {
        fputs("task execution state mismatch on resume\n", stderr);
        abort();
    }
#ifdef VO4_INTERNAL_COROUTINE_STATE
    vo_co_checkpoint();
#endif
}

static void task_entry(void) {
    Task *task = &tasks[current_task];
#ifdef VO4_INTERNAL_COROUTINE_STATE
    int result = -1;
    if (state_fatal_peer)
        result = vo_generated_program_main();
    else if (vo_co_run(vo_generated_program_main, &result) != task->coroutine.outcome)
        abort();
    if (result != (task->coroutine.outcome ? -1 : 0) || !state_empty(current_state()) ||
        (!task->coroutine.outcome && task->yields != 2)) {
#else
    if (vo_generated_program_main() != 0 || !state_empty(current_state()) ||
#ifdef VO_PROBE_COORDINATED_FATAL
        (!stack_fatal && task->yields != 2)) {
#elif defined(VO_PROBE_GENERATED_COORDINATED)
        (!generated_fatal && task->yields != 2)) {
#else
        task->yields != 2) {
#endif
#endif
        fputs("task did not clean up its own execution state\n", stderr);
        abort();
    }
    task->state = current_state();
    task->completed = 1;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (!vo_co_complete(&task->coroutine) || vo_co_complete(&task->coroutine) ||
        vo_co_retire(&task->coroutine))
        abort();
#endif
    yield_to_scheduler(1);
    abort();
}

#ifdef _WIN32
static VOID WINAPI fiber_task_entry(void *unused) {
    (void)unused;
    task_entry();
}
#else
static int failed_mapping(Task *task) {
    int saved_error = errno;
    if (munmap(task->mapping, task->mapping_size) != 0)
        perror("failed to release alternate stack");
    task->mapping = NULL;
    errno = saved_error;
    return 0;
}

static int initialize_task(Task *task) {
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0) {
        errno = EINVAL;
        return 0;
    }
    size_t usable = 1024 * 1024;
    task->mapping_size = usable + (size_t)page * 2;
    task->mapping = mmap(NULL, task->mapping_size, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (task->mapping == MAP_FAILED)
        return 0;
    task->bottom = (char *)task->mapping + page;
    if (mprotect(task->bottom, usable, PROT_READ | PROT_WRITE) != 0)
        return failed_mapping(task);
#ifdef __APPLE__
    uintptr_t top = ((uintptr_t)task->bottom + usable) & ~(uintptr_t)15;
    uintptr_t *frame = (uintptr_t *)(top - 16);
    frame[0] = 0;
    frame[1] = 0;
    task->context.machine.fp = (uintptr_t)frame;
    task->context.machine.lr = (uintptr_t)vo_probe_start;
    task->context.machine.sp = (uintptr_t)frame;
    __asm__ volatile("mrs %0, fpcr" : "=r"(task->context.machine.fpcr));
    __asm__ volatile("mrs %0, fpsr" : "=r"(task->context.machine.fpsr));
#else
    if (getcontext(&task->context.machine) != 0)
        return failed_mapping(task);
    task->context.machine.uc_stack.ss_sp = task->bottom;
    task->context.machine.uc_stack.ss_size = usable;
    task->context.machine.uc_link = NULL;
    makecontext(&task->context.machine, child_entry, 0);
#endif
    return 1;
}
#endif

static void step(int index) {
    Task *task = &tasks[index];
    if (!state_empty(current_state()) || task->completed)
        abort();
    current_task = index;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (!vo_co_enter(&task->coroutine))
        abort();
#else
#ifdef VO4_RUNTIME_VALIDATE
    if (task->roots_registered) {
        VoDebugOwnerStack **link = &vo_debug_suspended_owner_stacks;
        while (*link && *link != &task->roots)
            link = &(*link)->next;
        if (!*link)
            abort();
        *link = task->roots.next;
        task->roots = (VoDebugOwnerStack){0};
        task->roots_registered = 0;
    }
#endif
    install_state(task->state);
#endif
#ifdef VO_PROBE_BREAK_OWNER_SWAP
    if (index == 0 && task->yields == 1)
        vo_owners = NULL;
#endif
#ifdef VO_PROBE_BREAK_FRAME_SWAP
    if (index == 0 && task->yields == 1)
        vo_exception_frames = NULL;
#endif
#ifdef VO_PROBE_BREAK_CATCH_SWAP
    if (index == 0 && task->yields == 2)
        vo_catch_context = NULL;
#endif
#ifdef _WIN32
    SwitchToFiber(task->fiber);
#else
    switch_context(&root, &task->context, task->bottom, 1024 * 1024, 0);
#endif
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (task->completed && (!vo_co_finish(&task->coroutine) ||
                            vo_co_finish(&task->coroutine)))
        abort();
#endif
    current_task = -1;
    if (!state_empty(current_state())) {
        fputs("scheduler retained task execution state\n", stderr);
        abort();
    }
#ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(1);
#endif
}

#ifdef VO4_INTERNAL_COROUTINE_STATE
static void forbidden_exit(void) { _Exit(96); }
static void forbidden_drop(void *slot) { (void)slot; _Exit(97); }

/* Use valid local storage with deliberately inconsistent links. No
   arbitrary address, signal handler or actual stack exhaustion is needed. */
static int containment_probe(const char *mode) {
    VoOwner a = {0}, b = {0}, missing = {0};
    VoExceptionFrame first = {0}, second = {0};
    VoCoroutineState co = {0};
    if (atexit(forbidden_exit)) return 98;
    state_deny_allocations = 1;
    if (!strcmp(mode, "owners") || !strcmp(mode, "missing")) {
        vo_track_value(&a, NULL, forbidden_drop, NULL);
        vo_track_value(&b, NULL, forbidden_drop, NULL);
        if (!strcmp(mode, "owners")) a.previous = &b;
        vo_cleanup_to(&missing);
    } else if (!strcmp(mode, "statics")) {
        vo_track_static_value(&a, NULL, forbidden_drop, NULL);
        a.static_next = &a;
        vo_cleanup_statics();
    } else if (!strcmp(mode, "frames")) {
        vo_exception_frame_push(&first, NULL);
        vo_exception_frame_push(&second, NULL);
        first.previous = &second;
        vo_cleanup_and_exit();
    } else if (!strcmp(mode, "invalidation")) {
        vo_track_value(&a, NULL, forbidden_drop, NULL);
        vo_invalidating_subtree = 1;
        vo_cleanup_and_exit();
    } else if (!strcmp(mode, "mismatch")) {
        vo_exception_frame_push(&first, NULL);
        vo_exception_frame_pop(&second);
    } else {
        if (!vo_co_init(&co) || !vo_co_enter(&co)) return 99;
        if (!strcmp(mode, "detached")) {
            co.boundary = &first;
            vo_exception_frames = &second;
        }
        vo_cleanup_and_exit();
    }
    return 100;
}
#endif

int main(int argc, char **argv) {
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (argc == 3 && !strcmp(argv[1], "--contain")) return containment_probe(argv[2]);
#endif
    int cleanup_first = argc == 2 && strcmp(argv[1], "--cleanup-first") == 0;
#ifdef VO_PROBE_GENERATED_COORDINATED
    if (argc != 1) {
#elif defined(VO_PROBE_COORDINATED_FATAL)
    int fatal_start = argc == 2 && strcmp(argv[1], "--fatal-start") == 0;
    int fatal_catch = argc == 2 && strcmp(argv[1], "--fatal-catch") == 0;
    int fatal_peer = argc == 2 && strcmp(argv[1], "--fatal-peer") == 0;
    if (argc != 1 && !cleanup_first && !fatal_start && !fatal_catch && !fatal_peer) {
#else
    if (argc != 1 && !cleanup_first) {
#endif
#ifdef VO_PROBE_GENERATED_COORDINATED
        fputs("usage: generated-task-probe\n", stderr);
#elif defined(VO_PROBE_COORDINATED_FATAL)
        fputs("usage: interleaved-probe [--cleanup-first|--fatal-start|--fatal-peer|--fatal-catch]\n", stderr);
#else
        fputs("usage: interleaved-probe [--cleanup-first]\n", stderr);
#endif
        return 2;
    }
#ifdef VO_PROBE_GENERATED_COORDINATED
    const char *generated_failure = getenv("VO_GENERATED_TASK_FAILURE");
    if (generated_failure) {
        if (strcmp(generated_failure, "1") == 0)
            generated_failure_part = 1;
        else if (strcmp(generated_failure, "2") == 0)
            generated_failure_part = 2;
#ifdef VO_PROBE_AUTO_TASKS
        else if (strcmp(generated_failure, "3") == 0)
            generated_failure_part = 3;
        else if (strcmp(generated_failure, "4") == 0)
            generated_failure_part = 4;
        else if (strcmp(generated_failure, "5") == 0)
            generated_failure_part = 5;
        else if (strcmp(generated_failure, "6") == 0)
            generated_failure_part = 6;
#endif
        else {
            fputs("invalid generated task failure control\n", stderr);
            return 2;
        }
    }
    const char *generated_actual = getenv("VO_GENERATED_TASK_ACTUAL_FATAL");
    if (generated_actual) {
        if (strcmp(generated_actual, "1") != 0 || generated_failure_part ||
                atexit(report_suspended_allocations) != 0) {
            fputs("invalid generated task fatal control\n", stderr);
            return 2;
        }
        generated_actual_fatal = 1;
    }
#ifdef VO_PROBE_AUTO_TASKS
    const char *secondary = getenv("VO_GENERATED_TASK_SECONDARY");
    if (secondary) {
        if (strcmp(secondary, "1") != 0) {
            fputs("invalid generated secondary exception control\n", stderr);
            return 2;
        }
        generated_secondary = 1;
    }
#endif
#endif
    const char *failure = getenv("VO_PROBE_FAIL_ALLOCATION");
    if (failure) {
        char *end;
        unsigned long value = strtoul(failure, &end, 10);
        if (!*failure || *end || !value || value > UINT_MAX || atexit(report_suspended_allocations) != 0)
            return 2;
        fail_allocation = (unsigned)value;
    }
#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
    const char *finalizer_oom = getenv("VO_PROBE_FINALIZER_FAILURE");
    if (finalizer_oom && strcmp(finalizer_oom, "all") == 0) {
        finalizer_failure = UINT_MAX;
    } else if (finalizer_oom) {
        char *end;
        unsigned long value = strtoul(finalizer_oom, &end, 10);
        if (!*finalizer_oom || *end || !value || value >= UINT_MAX) {
            fputs("invalid finalizer allocation-failure control\n", stderr);
            return 2;
        }
        finalizer_failure = (unsigned)value;
    }
#endif
    if (!state_empty(current_state()))
        return 1;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    state_case = getenv("VO_CO_CASE");
    /* Pointer bookkeeping only: this is not a generated pending throw. */
    VoCoroutineState pending_test = {0};
    VoExceptionRecord pending_record = {0};
    VoRuntimeState other_runtime = {0};
    unsigned state_allocations = allocation_attempts;
    fail_allocation = state_allocations + 1;
    if (!vo_co_init(&pending_test)) abort();
    vo_active_runtime = &other_runtime;
    if (vo_co_enter(&pending_test)) abort();
    vo_active_runtime = &vo_default_runtime;
    if (!vo_co_enter(&pending_test)) abort();
    vo_pending_exception = &pending_record;
    if (!vo_co_park(&pending_test) || pending_test.pending != &pending_record ||
        vo_pending_exception || !vo_co_enter(&pending_test) ||
        vo_pending_exception != &pending_record) abort();
    vo_pending_exception = NULL;
    if (!vo_co_complete(&pending_test) || !vo_co_finish(&pending_test) ||
        !vo_co_retire(&pending_test)) abort();
    if (allocation_attempts != state_allocations || tracked_malloc(1)) abort();
    fail_allocation = 0;
    for (int i = 0; i < 2; ++i) {
        if (!vo_co_init(&tasks[i].coroutine) || vo_co_init(&tasks[i].coroutine) ||
            vo_co_finish(&tasks[i].coroutine) || vo_co_retire(&tasks[i].coroutine))
            abort();
    }
#endif
#ifdef _WIN32
    scheduler_fiber = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!scheduler_fiber)
        return 1;
    for (int i = 0; i < 2; ++i) {
        tasks[i].fiber = CreateFiberEx(64 * 1024, 1024 * 1024,
                                       FIBER_FLAG_FLOAT_SWITCH, fiber_task_entry, NULL);
        if (!tasks[i].fiber) {
            for (int j = 0; j < i; ++j)
                DeleteFiber(tasks[j].fiber);
            if (!ConvertFiberToThread())
                fputs("failed to release scheduler fiber\n", stderr);
            return 1;
        }
    }
#else
    child_body_entry = task_entry;
    for (int i = 0; i < 2; ++i)
        if (!initialize_task(&tasks[i])) {
            int saved_error = errno;
            for (int j = 0; j < i; ++j)
                if (munmap(tasks[j].mapping, tasks[j].mapping_size) != 0)
                    perror("failed to release alternate stack");
            errno = saved_error;
            perror("alternate stack initialization");
            return 1;
        }
#endif

#ifdef VO_PROBE_GENERATED_COORDINATED
    step(0);
    step(1);
    step(0);
    if (tasks[0].yields != 2 || !tasks[0].state.caught || tasks[1].yields != 1) {
        fputs("generated task did not suspend in a catch\n", stderr);
        return 1;
    }
    step(1);
#ifdef VO_PROBE_AUTO_TASKS
    if (generated_failure_part == 3 || generated_failure_part == 4) {
        if (generated_fatal || tasks[1].yields != 2 || !tasks[1].state.caught)
            return 1;
        step(1);
    }
#endif
    if (generated_failure_part) {
        if (!generated_fatal || !tasks[1].completed || tasks[0].completed) {
            fputs("generated task did not reach the modeled failure\n", stderr);
            return 1;
        }
        step(0);
    } else {
        if (generated_fatal || tasks[1].yields != 2 || !tasks[1].state.caught)
            return 1;
        step(0);
        step(1);
    }
    if (!tasks[0].completed || !tasks[1].completed || live_blocks ||
            !state_empty(current_state()) || vo_pending_expirations || vo_invalidating_subtree) {
        fprintf(stderr, "generated task cleanup incomplete: live=%zu\n", live_blocks);
        return 1;
    }
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_debug_suspended_owner_stacks)
        abort();
#endif
    if (!generated_task_results_valid())
        return 1;
    goto release_stacks;
#elif defined(VO_PROBE_COORDINATED_FATAL)
    if (fatal_start || fatal_catch || fatal_peer) {
        step(0);
        step(1);
        if (fatal_catch || fatal_peer) {
            if (stack_fatal || tasks[1].completed) {
                fputs("fatal cleanup scenario failed to suspend the peer\n", stderr);
                return 1;
            }
            step(0);
            if (fatal_catch) {
                if (!stack_contexts[0] || !stack_contexts[0]->pending) {
                    fputs("fatal cleanup scenario did not suspend in a catch\n", stderr);
                    return 1;
                }
                step(1);
            }
        }
        int failed = fatal_peer ? 0 : 1;
        int suspended = 1 - failed;
        if (!stack_fatal || !tasks[failed].completed || tasks[suspended].completed) {
            fputs("fatal cleanup scenario did not reach the expected failure\n", stderr);
            return 1;
        }
        step(suspended);
        if (!tasks[suspended].completed || live_blocks || !state_empty(current_state()) ||
            vo_pending_expirations || vo_invalidating_subtree ||
            stack_contexts[0] || stack_contexts[1]) {
            fprintf(stderr, "fatal cleanup incomplete: live=%zu\n", live_blocks);
            return 1;
        }
#ifdef VO_PROBE_FATAL_FINALIZER_ACTIONS
        if (finalizer_objects + finalizer_object_failures != 2 ||
            finalizer_exceptions + finalizer_exception_failures != 2 ||
            finalizer_released != finalizer_objects) {
            fputs("fatal finalizer outcomes are inconsistent\n", stderr);
            return 1;
        }
        printf("finalizer outcomes: %u %u %u %u %u\n", finalizer_objects,
               finalizer_object_failures, finalizer_exceptions, finalizer_exception_failures,
               fatal_cleanup_allocations);
#else
        if (fatal_cleanup_allocations) {
            fputs("fatal cleanup attempted allocation\n", stderr);
            return 1;
        }
#endif
        if (stack_inner_entered[0] != 1 || stack_inner_entered[1] != (fatal_start ? 0u : 1u)) {
            fputs("fatal cleanup scenario entered unexpected scopes\n", stderr);
            return 1;
        }
        for (int i = 0; i < 2; ++i)
            if (stack_destroyed[i] != stack_created[i] || stack_finally[i] != 1 ||
                stack_inner_finally[i] != stack_inner_entered[i] ||
                stack_catch_resumed[i] || stack_outer_caught[i]) {
                fputs("fatal cleanup did not run finalizers exactly once\n", stderr);
                return 1;
            }
#ifdef VO4_RUNTIME_VALIDATE
        if (vo_debug_suspended_owner_stacks) {
            fputs("fatal cleanup retained suspended root registrations\n", stderr);
            return 1;
        }
#endif
        goto release_stacks;
    }
#endif

#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (state_case) {
        int ready = state_mode("ready");
        int startup = state_mode("startup");
        int fail_throw = state_mode("fatal") || state_mode("fatal-secondary") ||
                         state_mode("persistent") || state_mode("fatal-catch") || state_mode("priority");
        int fatal = startup || fail_throw;
        if (vo_co_shutdown()) abort();
        if (!ready) step(0);
        if (startup) fail_allocation = allocation_attempts + 1;
        step(1);
        if (state_mode("catch") || state_mode("pending") || state_mode("fatal-catch")) {
            step(0);
            if (tasks[0].yields != 2 || !!tasks[0].state.caught == state_mode("pending")) abort();
        }
        if (fail_throw) {
            if (state_mode("priority") && !vo_co_cancel(&tasks[0].coroutine)) abort();
            state_throw_fault = state_mode("fatal-catch") ? 2 : 1;
            step(1);
        } else if (!startup) {
            if (!state_mode("pending-oom") &&
                (!vo_co_cancel(&tasks[0].coroutine) || vo_co_cancel(&tasks[0].coroutine))) abort();
            step(0);
            /* Secondary OOM leaves the original exception available to its catch. */
            if (state_mode("pending-oom")) {
                if (tasks[0].yields != 2 || !tasks[0].state.caught) abort();
                step(0);
            }
        }
        if (fatal) {
            VoCoroutineState *peer = vo_co_fatal_peer();
            if (!peer || vo_co_shutdown() || vo_co_cancel(peer)) abort();
            if (peer == &tasks[0].coroutine) step(0);
            else if (peer == &tasks[1].coroutine) step(1);
            else abort();
            if (vo_co_fatal_peer()) abort();
        } else {
            step(1);
            step(1);
        }
        if (!tasks[0].completed || tasks[0].coroutine.outcome != (fatal ? VO_CO_FATAL :
                state_mode("pending-oom") ? VO_CO_NORMAL : VO_CO_CANCELLED))
            abort();
        if (!tasks[1].completed || tasks[1].coroutine.outcome != (fatal ? VO_CO_FATAL : VO_CO_NORMAL) ||
            vo_active_runtime->coroutine_fatal != fatal || live_blocks || !vo_co_clear_runtime()) abort();
        for (int i = 0; i < 2; ++i) {
            unsigned entered = i ? !startup : !ready;
            if (state_opened[i] != entered || state_closed[i] != entered || state_handles[i] ||
                state_inner[i] != entered || state_outer[i] != entered ||
                vo_co_cancel(&tasks[i].coroutine) || !vo_co_retire(&tasks[i].coroutine)) abort();
        }
        if (!vo_co_shutdown() || vo_co_shutdown()) abort();
        goto release_stacks;
    }
#endif
    step(0);
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (getenv("VO_CO_TEST_FATAL_PEER")) {
        if (tasks[0].yields != 1 || tasks[0].completed ||
            tasks[0].coroutine.phase != VO_CO_SUSPENDED ||
            atexit(report_suspended_allocations) != 0)
            abort();
        state_fatal_peer = 1;
        size_t peer = 0;
        for (size_t i = 0; i < live_blocks; ++i) peer += live_origins[i] == 0;
        fprintf(stderr, "suspended task 0 origin allocations before injection: %zu\n", peer);
        fail_allocation = allocation_attempts + 1;
        fputs("fatal injection armed with task 0 suspended\n", stderr);
    }
#endif
#if defined(VO_PROBE_DUPLICATE_ROOT) || defined(VO_PROBE_DUPLICATE_STRONG) || \
    defined(VO_PROBE_DUPLICATE_STATIC) || defined(VO_PROBE_STATIC_ROOT) || \
    defined(VO_PROBE_REGISTRY_CYCLE) || defined(VO_PROBE_WEAK_COUNT)
    VoOwner *first_owner = tasks[0].state.owners;
    VoOwner *strong_owner = first_owner;
    while (strong_owner && !strong_owner->object)
        strong_owner = strong_owner->previous;
    if (!first_owner || !strong_owner)
        abort();
#ifdef VO_PROBE_DUPLICATE_ROOT
    VoDebugOwnerStack duplicate = {first_owner, vo_debug_suspended_owner_stacks};
    vo_debug_suspended_owner_stacks = &duplicate;
#elif defined(VO_PROBE_DUPLICATE_STRONG)
    VoOwner duplicate_owner = {.object = strong_owner->object};
    VoDebugOwnerStack duplicate = {&duplicate_owner, vo_debug_suspended_owner_stacks};
    vo_debug_suspended_owner_stacks = &duplicate;
#elif defined(VO_PROBE_DUPLICATE_STATIC)
    VoOwner duplicate_static = {.object = strong_owner->object, .static_next = vo_static_owners};
    vo_static_owners = &duplicate_static;
#elif defined(VO_PROBE_STATIC_ROOT)
    vo_static_owners = first_owner;
#elif defined(VO_PROBE_REGISTRY_CYCLE)
    tasks[0].roots.next = &tasks[0].roots;
#elif defined(VO_PROBE_WEAK_COUNT)
    if (!strong_owner->object->weak_block)
        abort();
    ++strong_owner->object->weak_block->weak_count;
#endif
    vo_validate_runtime(1);
    abort();
#endif
    step(1);
    if (tasks[0].yields != 1 || tasks[1].yields != 1 ||
        tasks[0].state.owners == tasks[1].state.owners || live_blocks < 4)
        return 1;
#ifdef VO4_INTERNAL_COROUTINE_STATE
    /* A failed, unrelated allocation must not disturb either retained stack. */
    unsigned before_failure = allocation_attempts;
    fail_allocation = before_failure + 1;
    if (tracked_malloc(1) || allocation_attempts != before_failure + 1 ||
        vo_co_retire(&tasks[0].coroutine) || vo_co_finish(&tasks[1].coroutine))
        abort();
    fail_allocation = 0;
    void *recovered = tracked_malloc(1);
    if (!recovered) abort();
    tracked_free(recovered);
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_debug_suspended_owner_stacks != &tasks[1].coroutine.roots ||
        tasks[1].coroutine.roots.next != &tasks[0].coroutine.roots)
        abort();
    tasks[1].coroutine.roots.next = NULL;
    if (vo_co_enter(&tasks[0].coroutine) || !vo_co_clear_runtime() ||
        tasks[0].coroutine.phase != VO_CO_SUSPENDED)
        abort();
    tasks[1].coroutine.roots.next = &tasks[1].coroutine.roots;
    if (vo_co_enter(&tasks[0].coroutine) || !vo_co_clear_runtime() ||
        tasks[0].coroutine.phase != VO_CO_SUSPENDED)
        abort();
    tasks[1].coroutine.roots.next = &tasks[0].coroutine.roots;
    vo_validate_runtime(1);
#endif
#endif
#ifndef VO_PROBE_EXPLICIT_PROPAGATION
    if (tasks[0].state.frames == tasks[1].state.frames)
        return 1;
#endif
    step(0);
    if (tasks[0].yields != 2)
        return 1;
#ifndef VO_PROBE_EXPLICIT_PROPAGATION
    if (!tasks[0].state.caught)
        return 1;
#endif
    if (!cleanup_first) {
        step(1);
        if (tasks[1].yields != 2 || live_blocks < 4)
            return 1;
#ifdef VO_PROBE_EXPLICIT_PROPAGATION
        if (!stack_contexts[0] || !stack_contexts[1] ||
            !stack_contexts[0]->pending || !stack_contexts[1]->pending ||
            stack_contexts[0]->pending == stack_contexts[1]->pending ||
            caught_code(stack_contexts[0]) != 100 || caught_code(stack_contexts[1]) != 101)
            return 1;
#else
        if (!tasks[1].state.caught || tasks[0].state.caught == tasks[1].state.caught)
            return 1;
#endif
    }
    step(0);
    if (!tasks[0].completed || tasks[1].completed || !live_blocks)
        return 1;
#ifdef VO_CO_TEST_RELEASE_STATUS
    if (state_opened[0] != 1 || state_closed[0] != 1 || state_handles[0] ||
        state_opened[1] != 1 || state_closed[1] || !state_handles[1])
        abort();
#endif
    if (cleanup_first) {
        if (tasks[1].yields != 1 || !tasks[1].state.owners)
            return 1;
#ifndef VO_PROBE_EXPLICIT_PROPAGATION
        if (!tasks[1].state.frames)
            return 1;
#endif
        step(1);
        if (tasks[1].yields != 2)
            return 1;
#ifndef VO_PROBE_EXPLICIT_PROPAGATION
        if (!tasks[1].state.caught)
            return 1;
#endif
    }
    step(1);
    if (!tasks[1].completed || live_blocks || !state_empty(current_state()) ||
        vo_pending_expirations || vo_invalidating_subtree) {
        fprintf(stderr, "interleaved runtime cleanup failed: live=%zu\n", live_blocks);
        return 1;
    }
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_debug_suspended_owner_stacks)
        abort();
#endif
#ifdef VO4_INTERNAL_COROUTINE_STATE
    for (int i = 0; i < 2; ++i)
        if (!vo_co_retire(&tasks[i].coroutine) || vo_co_retire(&tasks[i].coroutine) ||
            vo_co_enter(&tasks[i].coroutine))
            abort();
    if (!vo_co_shutdown()) abort();
#endif
#ifdef VO_CO_TEST_RELEASE_STATUS
    if (state_opened[1] != 1 || state_closed[1] != 1 || state_handles[1])
        abort();
#endif
#if defined(VO_PROBE_COORDINATED_FATAL) || defined(VO_PROBE_GENERATED_COORDINATED) || defined(VO4_INTERNAL_COROUTINE_STATE)
release_stacks:
#endif
#ifdef _WIN32
    DeleteFiber(tasks[0].fiber);
    DeleteFiber(tasks[1].fiber);
    if (!ConvertFiberToThread())
        return 1;
#else
    for (int i = 0; i < 2; ++i)
        if (munmap(tasks[i].mapping, tasks[i].mapping_size) != 0) {
            perror("alternate stack release");
            return 1;
        }
#endif
#ifdef VO4_INTERNAL_COROUTINE_STATE
    if (state_case) {
        printf("retired both stacks: %s live=%zu\n", state_case, live_blocks);
        return vo_active_runtime->coroutine_fatal ? EXIT_FAILURE : EXIT_SUCCESS;
    }
#endif
#ifdef VO_PROBE_COORDINATED_FATAL
    if (fatal_start || fatal_catch || fatal_peer) {
        puts("PASS test-only coordinated fatal cleanup");
        return 0;
    }
#endif
#ifdef VO_PROBE_GENERATED_COORDINATED
    puts("PASS generated coordinated task cleanup");
#elif defined(VO_PROBE_EXPLICIT_PROPAGATION)
    puts("PASS interleaved explicit propagation, owners and allocation ledger");
#else
    puts("PASS interleaved owners, exception frames, catch contexts and allocation ledger");
#endif
    return 0;
}
