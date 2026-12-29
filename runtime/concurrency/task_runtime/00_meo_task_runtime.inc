#include <time.h>
#ifdef _WIN32
#include <windows.h>
typedef void *MeoStack;
#else
#include <sys/mman.h>
#include <unistd.h>
#ifdef __APPLE__
#if !defined(__aarch64__) || defined(__arm64e__)
#error Task stacks require non-arm64e Apple Silicon on macOS
#endif
typedef struct { uint64_t x[10], fp, lr, sp, fpcr, fpsr, pad, d[8]; } MeoMachine;
void meo_stack_swap(MeoMachine *, MeoMachine *);
__asm__(".text\n.p2align 2\n.globl _meo_stack_swap\n_meo_stack_swap:\n"
 "stp x19,x20,[x0]\nstp x21,x22,[x0,#16]\nstp x23,x24,[x0,#32]\n"
 "stp x25,x26,[x0,#48]\nstp x27,x28,[x0,#64]\nstp x29,x30,[x0,#80]\n"
 "mov x9,sp\nmrs x10,fpcr\nstp x9,x10,[x0,#96]\nmrs x9,fpsr\nstr x9,[x0,#112]\n"
 "stp d8,d9,[x0,#128]\nstp d10,d11,[x0,#144]\nstp d12,d13,[x0,#160]\nstp d14,d15,[x0,#176]\n"
 "ldp x19,x20,[x1]\nldp x21,x22,[x1,#16]\nldp x23,x24,[x1,#32]\n"
 "ldp x25,x26,[x1,#48]\nldp x27,x28,[x1,#64]\nldp x29,x30,[x1,#80]\n"
 "ldp d8,d9,[x1,#128]\nldp d10,d11,[x1,#144]\nldp d12,d13,[x1,#160]\nldp d14,d15,[x1,#176]\n"
 "ldr x9,[x1,#112]\nmsr fpsr,x9\nldp x9,x10,[x1,#96]\nmsr fpcr,x10\nmov sp,x9\nret\n");
#elif defined(__linux__)
#include <ucontext.h>
typedef ucontext_t MeoMachine;
#else
#error No task stack backend for this target
#endif
#ifdef __has_feature
#if __has_feature(address_sanitizer)
#define MEO_TASK_ASAN 1
#elif __has_feature(thread_sanitizer)
#define MEO_TASK_TSAN 1
#endif
#endif
#if defined(MEO_TASK_ASAN) || defined(__SANITIZE_ADDRESS__)
#include <sanitizer/common_interface_defs.h>
#define MEO_TASK_ASAN 1
#endif
#ifdef MEO_TASK_TSAN
#include <sanitizer/tsan_interface.h>
#endif
typedef struct {
    MeoMachine machine; void *mapping, *fake; const void *bottom; size_t size, length;
#ifdef MEO_TASK_TSAN
    void *fiber;
#endif
} MeoStack;
#endif
typedef struct MeoTask MeoTask;
typedef struct { MeoObject header; MeoTask *task; } MeoTaskHandle;
typedef void (*MeoTaskBody)(MeoObject *, void *);
#ifdef MEO_DEBUG_TASKS
typedef struct {
    uint64_t words[8]; /* first member, addressed by links in the descriptor */
    uint64_t *previous;
} MeoTaskLink;
#endif
struct MeoTask {
    MeoCoroutineState co;
#ifdef MEO_DEBUG_TASKS
    uint64_t debug_id, debug_isolate, debug_parent;
    MeoTaskLink debug_link;
#endif
    MeoStack stack;
    uintptr_t stack_floor;
    size_t charge_kib;
    MeoTask *next, *waiting, *first, *last, *wait_next;
#ifdef MEO_ASYNC_OPERATIONS
    struct MeoIoWait *io_wait;
#endif
#ifdef MEO_CHANNELS
    struct MeoChannelOp *channel_wait;
#endif
    MeoTaskBody body;
    MeoOwner environment;
    void *result;
    void (*drop)(void *);
    size_t refs;
    uint64_t cleanup_ticks;
    unsigned atomic_depth;
#ifdef MEO_RUNTIME_VALIDATE
    clock_t atomic_start;
#endif
    int queued, finished, observed, cancelled_wait;
#ifdef MEO_ISOLATES
    struct MeoIsolate *child;
    MeoHeap child_heap;
    char failure[128];
#endif
#ifdef MEO_RUNTIME_VALIDATE
    MeoDebugOwnerStack roots;
#endif
};
static MEO_RUNTIME_THREAD_LOCAL MeoStack meo_scheduler_stack;
#if defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE)
#define MEO_STACK_INITIAL_KIB 16
#define MEO_STACK_DEFAULT_BUDGET_KIB 1024
#elif defined(__ANDROID__) || defined(MEO_IOS_APP) || defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
#define MEO_STACK_INITIAL_KIB 32
#define MEO_STACK_DEFAULT_BUDGET_KIB 16384
#else
#define MEO_STACK_INITIAL_KIB 64
#define MEO_STACK_DEFAULT_BUDGET_KIB 65536
#endif
#ifndef MEO_TASK_STACK_MAX_KIB
#define MEO_TASK_STACK_MAX_KIB 1024
#endif
#if MEO_TASK_STACK_MAX_KIB < 128 || MEO_TASK_STACK_MAX_KIB % 64 || MEO_TASK_STACK_MAX_KIB > (SIZE_MAX - 131072) / 1024
#error MEO_TASK_STACK_MAX_KIB must be a multiple of 64 and at least 128
#endif
#define MEO_STACK_BYTES ((size_t)MEO_TASK_STACK_MAX_KIB * 1024)
#ifndef MEO_TASK_STACK_CHARGE_KIB
#define MEO_TASK_STACK_CHARGE_KIB MEO_STACK_DEFAULT_BUDGET_KIB
#endif
#ifndef MEO_PROCESS_STACK_CHARGE_KIB
#define MEO_PROCESS_STACK_CHARGE_KIB MEO_STACK_DEFAULT_BUDGET_KIB
#endif
#if MEO_TASK_STACK_CHARGE_KIB < 1 || MEO_PROCESS_STACK_CHARGE_KIB < 1 || MEO_TASK_STACK_CHARGE_KIB > SIZE_MAX || MEO_PROCESS_STACK_CHARGE_KIB > SIZE_MAX
#error Invalid charged stack budget
#endif
#ifndef MEO_TASK_STACK_BUDGET_MIB
#define MEO_TASK_STACK_BUDGET_MIB 256
#endif
#ifndef MEO_PROCESS_STACK_BUDGET_MIB
#define MEO_PROCESS_STACK_BUDGET_MIB MEO_TASK_STACK_BUDGET_MIB
#endif
#if MEO_TASK_STACK_BUDGET_MIB < 1 || MEO_TASK_STACK_BUDGET_MIB > SIZE_MAX / 1048576 || MEO_PROCESS_STACK_BUDGET_MIB < 1 || MEO_PROCESS_STACK_BUDGET_MIB > SIZE_MAX / 1048576
#error Invalid stack reservation budget
#endif
#define meo_live_stacks (meo_active_runtime->live_stacks)
static MEO_RUNTIME_THREAD_LOCAL MeoTask *meo_current, *meo_ready, *meo_tail;
#ifdef MEO_ISOLATES
static void meo_isolate_cancel(MeoTask *task);
#ifdef MEO_ASYNC_OPERATIONS
static void meo_io_unwait(MeoTask *task);
#endif
#ifdef MEO_CHANNELS
static void meo_channel_cancel(MeoTask *task);
static void meo_channel_collect(void);
#endif
static void meo_lock(void);
static void meo_unlock(void);
#endif
static size_t meo_process_stacks, meo_process_charge_kib;
static const char *meo_stack_charge(MeoTask *task, size_t wanted) {
    size_t delta = wanted - task->charge_kib;
    int initial = !task->charge_kib;
    const char *error = NULL;
#ifdef MEO_ISOLATES
    meo_lock();
#endif
    if (initial && (meo_live_stacks >= (size_t)MEO_TASK_STACK_BUDGET_MIB * 1024 / MEO_TASK_STACK_MAX_KIB ||
                    meo_process_stacks >= (size_t)MEO_PROCESS_STACK_BUDGET_MIB * 1024 / MEO_TASK_STACK_MAX_KIB))
        error = "MEO task stack budget exhausted\n";
    else if (delta > MEO_TASK_STACK_CHARGE_KIB - meo_active_runtime->stack_charge_kib)
        error = "MEO isolate stack charge exhausted\n";
    else if (delta > MEO_PROCESS_STACK_CHARGE_KIB - meo_process_charge_kib)
        error = "MEO process stack charge exhausted\n";
    else {
        if (initial) { ++meo_live_stacks; ++meo_process_stacks; }
        meo_active_runtime->stack_charge_kib += delta;
        meo_process_charge_kib += delta;
        task->charge_kib = wanted;
    }
#ifdef MEO_ISOLATES
    meo_unlock();
#endif
    return error;
}
static void meo_stack_refund(MeoTask *task) {
#ifdef MEO_ISOLATES
    meo_lock();
#endif
    if (!meo_live_stacks || !meo_process_stacks || !task->charge_kib ||
        meo_active_runtime->stack_charge_kib < task->charge_kib || meo_process_charge_kib < task->charge_kib) abort();
    --meo_live_stacks; --meo_process_stacks;
    meo_active_runtime->stack_charge_kib -= task->charge_kib;
    meo_process_charge_kib -= task->charge_kib;
    task->charge_kib = 0;
#ifdef MEO_ISOLATES
    meo_unlock();
#endif
}
/* Measure a real callee frame, not an ASan fake-stack local. */
static __attribute__((noinline)) void meo_task_check_stack(void) {
    uintptr_t frame = (uintptr_t)__builtin_frame_address(0);
    if (frame <= meo_current->stack_floor) {
        if (!meo_active_runtime->coroutine_fatal)
            fputs("MEO task stack capacity exhausted\n", stderr);
        meo_co_unwind(MEO_CO_FATAL);
    }
    uintptr_t top = meo_current->stack_floor - 65536 + MEO_STACK_BYTES;
    if (frame >= top || meo_active_runtime->coroutine_fatal) return;
    /* High-water estimate, including 8 KiB slack, rounded up in 16 KiB units. */
    size_t wanted = ((top - frame + 8192 + 16383) / 16384) * 16;
    if (wanted <= meo_current->charge_kib) return;
    const char *error = meo_stack_charge(meo_current, wanted);
    if (error) { fputs(error, stderr); meo_co_unwind(MEO_CO_FATAL); }
}
static MEO_RUNTIME_THREAD_LOCAL unsigned meo_ticks;
static MEO_RUNTIME_THREAD_LOCAL clock_t meo_turn;
static void meo_task_entry(void);
#ifdef _WIN32
static VOID WINAPI meo_task_fiber(void *unused) { (void)unused; meo_task_entry(); }
#endif
static int meo_stack_create(MeoStack *stack) {
#ifdef _WIN32
    *stack = CreateFiberEx(MEO_STACK_INITIAL_KIB * 1024, MEO_STACK_BYTES, FIBER_FLAG_FLOAT_SWITCH, meo_task_fiber, NULL);
    return *stack != NULL;
#else
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || page > 65536 || MEO_STACK_BYTES % (size_t)page) return 0;
    stack->size = MEO_STACK_BYTES;
    stack->length = stack->size + 2 * (size_t)page;
    stack->mapping = mmap(NULL, stack->length, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (stack->mapping == MAP_FAILED) return 0;
    void *base = (char *)stack->mapping + page;
    stack->bottom = base;
    if (mprotect(base, stack->size, PROT_READ | PROT_WRITE) != 0) goto failed;
#ifdef __APPLE__
    stack->machine.sp = (uintptr_t)base + stack->size - 16;
    stack->machine.fp = stack->machine.sp;
    stack->machine.lr = (uintptr_t)meo_task_entry;
    __asm__ volatile("mrs %0, fpcr" : "=r"(stack->machine.fpcr));
    __asm__ volatile("mrs %0, fpsr" : "=r"(stack->machine.fpsr));
#else
    if (getcontext(&stack->machine)) goto failed;
    stack->machine.uc_stack.ss_sp = base;
    stack->machine.uc_stack.ss_size = stack->size;
    stack->machine.uc_link = NULL;
    makecontext(&stack->machine, meo_task_entry, 0);
#endif
#ifdef MEO_TASK_TSAN
    stack->fiber = __tsan_create_fiber(0);
#endif
    return 1;
failed:
    if (munmap(stack->mapping, stack->length)) abort();
    return 0;
#endif
}
static int meo_stack_init(MeoTask *task, const char *failure) {
    const char *error = meo_stack_charge(task, MEO_STACK_INITIAL_KIB);
    if (error) { fputs(error, stderr); return 0; }
    if (meo_stack_create(&task->stack)) return 1;
    meo_stack_refund(task);
    fputs(failure, stderr);
    return 0;
}
static void meo_stack_switch(MeoStack *from, MeoStack *to, int final) {
#ifdef MEO_TASK_ASAN
    __sanitizer_start_switch_fiber(final ? NULL : &from->fake, to->bottom, to->size);
#elif defined(MEO_TASK_TSAN)
    if (!from->fiber) from->fiber = __tsan_get_current_fiber();
    __tsan_switch_to_fiber(to->fiber, 0);
#endif
#ifdef _WIN32
    SwitchToFiber(*to);
#elif defined(__APPLE__)
    meo_stack_swap(&from->machine, &to->machine);
#else
    if (swapcontext(&from->machine, &to->machine)) { perror("swapcontext"); abort(); }
#endif
#ifdef MEO_TASK_ASAN
    __sanitizer_finish_switch_fiber(from->fake, NULL, NULL);
#endif
}
#ifdef MEO_DEBUG_TASKS
/* Zero is unavailable. Never recycle an identity, even across isolates. */
static uint64_t meo_debug_task_sequence;
static uint64_t meo_debug_task_id(void) {
    uint64_t id = __atomic_load_n(&meo_debug_task_sequence, __ATOMIC_RELAXED);
    while (id != UINT64_MAX)
        if (__atomic_compare_exchange_n(&meo_debug_task_sequence, &id, id + 1, 0,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return id + 1;
    return 0;
}
/* Intrusive, non-owning index. Only the owning scheduler mutates it.
   Row order is task, isolate, parent, state, wait, flags, frame, link. */
static void meo_debug_link_task(MeoTask *task, unsigned state) {
    uint64_t *header = meo_active_runtime->debug_tasks;
    header[0] = 0;
    uint64_t *row = task->debug_link.words;
    row[0] = task->debug_id;
    row[1] = task->debug_isolate;
    row[2] = task->debug_parent;
    row[3] = state;
    row[7] = header[3];
    task->debug_link.previous = &header[3];
    if (row[7]) ((MeoTaskLink *)(uintptr_t)row[7])->previous = &row[7];
    header[3] = (uintptr_t)row;
    ++header[16];
}
static void meo_debug_task_finish(MeoTask *task) {
    meo_active_runtime->debug_tasks[0] = 0;
    if (task->debug_link.previous) {
        uint64_t next = task->debug_link.words[7];
        *task->debug_link.previous = next;
        if (next) ((MeoTaskLink *)(uintptr_t)next)->previous = task->debug_link.previous;
        task->debug_link.previous = NULL;
        --meo_active_runtime->debug_tasks[16];
    }
    uint64_t *end = meo_active_runtime->debug_tasks + 4;
    end[0] = task->debug_id;
    end[1] = task->debug_isolate;
    end[2] = task->debug_parent;
    end[3] = task->co.outcome == MEO_CO_CANCELLED || task->co.cancel_requested ? 8 : 7;
}
#endif
static void meo_task_queue(MeoTask *task, int priority) {
#ifdef MEO_DEBUG_TASKS
    task->debug_link.words[3] = 5;
    task->debug_link.words[4] = 0;
    task->debug_link.words[5] = task->co.cancel_requested || task->cancelled_wait;
    if (task->debug_link.words[5]) task->debug_link.words[6] = 0;
#endif
    if (task->queued) {
        if (!priority || meo_ready == task) return;
        MeoTask *prev = meo_ready;
        while (prev->next != task) prev = prev->next;
        prev->next = task->next;
        if (meo_tail == task) meo_tail = prev;
    }
    task->queued = 1;
    task->next = priority ? meo_ready : NULL;
    if (priority || !meo_tail) meo_ready = task; else meo_tail->next = task;
    if (!priority || !meo_tail) meo_tail = task;
}
static void meo_task_unwait(MeoTask *task) {
    MeoTask *target = task->waiting, *prev = NULL;
    if (!target) return;
    MeoTask **link = &target->first;
    while (*link != task) { prev = *link; link = &prev->wait_next; }
    *link = task->wait_next;
    if (target->last == task) target->last = prev;
    task->waiting = task->wait_next = NULL;
}
static void meo_task_wake(MeoTask *target, int cancelled) {
    while (target->first) {
        MeoTask *waiter = target->first;
        meo_task_unwait(waiter);
        waiter->cancelled_wait = cancelled;
        meo_task_queue(waiter, 0);
    }
}
static void meo_task_release(void *slot) {
    MeoTask *task = *(MeoTask **)slot;
    if (--task->refs) return;
    if (!task->finished || task->queued || task->first || task->waiting) abort();
#ifdef MEO_ISOLATES
    if (task->failure[0] && !task->observed)
        fprintf(stderr, "MEO unobserved isolate failure: %s\n", task->failure);
#endif
    if (task->co.error && !task->observed) {
        fprintf(stderr, "MEO unobserved task exception '%s' at %s:%d\n",
                task->co.error->name, task->co.error->path, task->co.error->line);
        meo_print_trace(task->co.error);
        meo_print_awaits(&task->co.awaits, task->co.error);
    }
    meo_exception_record_drop(&task->co.error);
    if (task->drop) task->drop(task->result);
    free(task->result);
#ifdef MEO_ISOLATES
    if (task->child_heap.bytes) abort();
#endif
    free(task);
}
static void meo_task_cancel(MeoTask *task) {
    if (task->finished || task->co.cancel_requested) return;
#ifdef MEO_DEBUG_TASKS
    meo_active_runtime->debug_tasks[0] = 0;
#endif
#ifdef MEO_ISOLATES
    if (task->child) { meo_isolate_cancel(task); return; }
#endif
#ifdef MEO_CHANNELS
    if (task->channel_wait) meo_channel_cancel(task);
#endif
#ifdef MEO_ASYNC_OPERATIONS
    if (task->io_wait) meo_io_unwait(task);
#endif
    task->co.cancel_requested = 1;
    meo_task_unwait(task);
    meo_task_wake(task, 1);
    if (task != meo_current) meo_task_queue(task, 1);
}
static void meo_task_destroy(MeoObject *object) {
    MeoTask *task = ((MeoTaskHandle *)object)->task;
    if (task) { meo_task_cancel(task); meo_task_release(&task); }
}
static void meo_task_publish(MeoTask *task, MeoTaskHandle *handle, MeoOwner *environment) {
    task->refs = 2; /* execution and public owner */
    handle->task = task;
    meo_disarm_owner(environment);
    task->environment.object = environment->object;
#ifdef MEO_RUNTIME_VALIDATE
    task->roots = (MeoDebugOwnerStack){&task->environment, meo_debug_suspended_owner_stacks};
    meo_debug_suspended_owner_stacks = &task->roots;
#endif
}
static void meo_task_retire(MeoTask *task) {
#ifdef MEO_RUNTIME_VALIDATE
    MeoDebugOwnerStack **link = &meo_debug_suspended_owner_stacks;
    while (*link != &task->roots) link = &(*link)->next;
    *link = task->roots.next;
#endif
    meo_destroy_subtree(task->environment.object);
    task->environment.object = NULL;
    meo_task_release(&task);
}
static void meo_task_launch(MeoTaskHandle *handle, MeoOwner *environment, MeoTaskBody body,
                           size_t size, void (*drop)(void *)) {
    if (!meo_current) MEO_STOP("task launch outside a running task");
    if (meo_active_runtime->coroutine_fatal || meo_current->co.outcome) {
        fputs("MEO cannot launch during task unwind\n", stderr); meo_cleanup_and_exit();
    }
    MeoTask *task = calloc(1, sizeof(*task));
    if (!task || (size && !(task->result = calloc(1, size)))) {
        free(task);
        meo_out_of_memory("MEO task allocation failed\n");
    }
    if (!meo_stack_init(task, "MEO task stack allocation failed\n")) {
        free(task->result); free(task); meo_cleanup_and_exit();
    }
    if (!meo_co_init(&task->co)) abort();
#ifdef MEO_DEBUG_TASKS
    task->debug_id = meo_debug_task_id();
    task->debug_parent = meo_current->debug_id;
    task->debug_isolate = meo_current->debug_isolate;
    meo_debug_link_task(task, 5);
#endif
    task->co.retain_error = 1;
    task->body = body; task->drop = drop;
    meo_task_publish(task, handle, environment);
    meo_task_queue(task, 0);
}
/* The owner stack unwinds on jumps, cancellation and exceptions. */
static void meo_atomic_leave(void *slot) {
    MeoTask *task = slot;
    if (task != meo_current || !task->atomic_depth) abort();
    --task->atomic_depth;
#ifdef MEO_RUNTIME_VALIDATE
    if (!task->atomic_depth && task->atomic_start != (clock_t)-1 &&
        (double)clock() - task->atomic_start > CLOCKS_PER_SEC)
        fputs("MEO long atomic block\n", stderr);
#endif
}
static void meo_atomic_enter(MeoOwner *guard) {
    if (!meo_current) MEO_STOP("atomic block outside a running task");
#ifdef MEO_RUNTIME_VALIDATE
    if (!meo_current->atomic_depth) meo_current->atomic_start = clock();
#endif
    ++meo_current->atomic_depth;
    meo_track_value(guard, meo_current, meo_atomic_leave, NULL);
}
static void meo_require_outside_atomic(void) {
    if (!meo_current) MEO_STOP("operation outside a running task");
    if (meo_current->atomic_depth) {
        fputs("MEO operation prohibited in atomic block\n", stderr);
        meo_cleanup_and_exit();
    }
}
/* Run all throwing checks before publishing a stack-backed waiter. */
static void meo_task_prepare_wait(void) {
    meo_co_checkpoint();
    meo_require_outside_atomic();
    if (meo_current->co.outcome || meo_current->co.finally_depth) {
        fputs("MEO suspension during cleanup\n", stderr);
        meo_cleanup_and_exit();
    }
}

/* No checkpoint between registration and switching to the scheduler. */
static void meo_task_park(void) {
    MeoTask *self = meo_current;
    if (!meo_co_park(&self->co)) abort();
#ifdef MEO_DEBUG_TASKS
    uint64_t *row = self->debug_link.words;
    row[3] = self->queued ? 5 : 9;
    if (self->waiting) { row[3] = 2; row[4] = self->waiting->debug_id; }
#ifdef MEO_CHANNELS
    else if (self->channel_wait) row[3] = 3;
#endif
#ifdef MEO_ASYNC_OPERATIONS
    else if (self->io_wait) row[3] = 4;
#endif
    row[6] = (uintptr_t)meo_debug_caller(self->co.frames);
    meo_active_runtime->debug_tasks[0] = 0;
#endif
    meo_stack_switch(&self->stack, &meo_scheduler_stack, 0);
    meo_co_checkpoint();
}

static void meo_task_yield(void) {
    meo_task_prepare_wait();
    meo_task_queue(meo_current, 0);
    meo_task_park();
}
/* Set before starting workers. One extra tick records exhaustion even at UINT32_MAX. */
static uint32_t meo_cleanup_budget;
static int meo_reserve_emergency_awaits(void) {
    MeoRuntimeState *r = meo_active_runtime;
    size_t local = sizeof(((MeoAwaitTrace *)0)->entries) / sizeof(MeoTraceEntry);
    size_t limit = r->trace_limits.emergency_awaits;
    if (limit <= local) return 1;
    size_t slots = sizeof(r->emergency) / sizeof(r->emergency[0]);
    if (limit - local <= SIZE_MAX / sizeof(*r->await_pool) / slots) {
        r->await_capacity = (limit - local) * slots;
        r->await_pool = malloc(r->await_capacity * sizeof(*r->await_pool));
        if (r->await_pool) return 1;
    }
    fputs("MEO emergency await storage allocation failed\n", stderr);
    return 0;
}
static void meo_release_emergency_awaits(void) {
    MeoRuntimeState *r = meo_active_runtime;
    if (r->await_live) abort();
    free(r->await_pool);
    r->await_pool = r->await_free = NULL;
    r->await_capacity = r->await_used = 0;
}
static int meo_configure_scheduler(void) {
    return meo_read_limit("MEO_CLEANUP_BUDGET", 10000, &meo_cleanup_budget) &&
           meo_configure_traces(&meo_default_runtime);
}
static void meo_task_checkpoint(void) {
    meo_co_checkpoint();
    if (meo_current->co.outcome != MEO_CO_CANCELLED) return;
    if (meo_current->cleanup_ticks < meo_cleanup_budget) { ++meo_current->cleanup_ticks; return; }
    if (meo_current->cleanup_ticks == meo_cleanup_budget) {
        ++meo_current->cleanup_ticks;
        fputs("MEO task cancellation cleanup budget exhausted\n", stderr);
    }
    meo_co_unwind(MEO_CO_CANCELLED);
}
static void meo_task_poll(void) {
    meo_task_checkpoint();
    if (!meo_current->atomic_depth && !meo_current->co.outcome && !meo_current->co.finally_depth &&
#ifndef MEO_ISOLATES
        meo_ready &&
#endif
        (++meo_ticks >= 256 ||
        (!(meo_ticks % 16) && clock() - meo_turn >= CLOCKS_PER_SEC / 500))) meo_task_yield();
}
/* Keep short histories inline. Only an extended delivery needs storage.
   Allocation failure truncates diagnostics without replacing the original error. */
static MeoExceptionRecord *meo_deliver_error(MeoTask *target, MeoTraceEntry site) {
    MeoExceptionRecord *error = target->co.error;
    MeoAwaitTrace *trace = &meo_await_trace;
    *trace = target->co.awaits;
    size_t local = sizeof(trace->entries) / sizeof(trace->entries[0]);
    MeoRuntimeState *r = meo_active_runtime;
    int emergency = error->emergency_message || error->permanent || error->pooled;
    uint32_t limit = emergency ? r->trace_limits.emergency_awaits : r->trace_limits.awaits;
    if (limit && !trace->truncated) {
        if (trace->count >= limit) trace->truncated = 1;
        else if (trace->count < local) trace->entries[trace->count++] = site;
        else if (emergency) {
            MeoEmergencyAwait *node = r->await_free;
            if (node) r->await_free = node->link;
            else if (r->await_used < r->await_capacity) node = &r->await_pool[r->await_used++];
            if (node) {
                ++r->await_live;
                node->record = *error;
                node->record.origin = error;
                node->record.extra_references = 0;
                node->record.permanent = 0;
                node->record.pooled = 1;
                node->site = site;
                if (!error->permanent) ++error->extra_references;
                ++trace->count;
                return &node->record;
            }
            trace->truncated = 1;
        }
        else {
            size_t extra = trace->count - local;
            MeoAwaitDelivery *delivery = NULL;
            if (extra < (SIZE_MAX - sizeof(*delivery)) / sizeof(site))
                delivery = malloc(sizeof(*delivery) + (extra + 1) * sizeof(site));
            if (delivery) {
                MeoExceptionRecord *origin = error->origin ? error->origin : error;
                delivery->record = *origin;
                delivery->record.origin = origin;
                delivery->record.extra_references = 0;
                ++origin->extra_references;
                for (size_t i = 0; i < extra; ++i)
                    delivery->extra[i] = ((MeoAwaitDelivery *)error)->extra[i];
                delivery->extra[extra] = site;
                ++trace->count;
                return &delivery->record;
            }
            trace->truncated = 1;
        }
    }
    if (!error->permanent) ++error->extra_references;
    return error;
}
static MeoTask *meo_task_await(MeoObject *handle, MeoOwner *guard, MeoTask **slot, MeoTraceEntry site) {
    meo_task_prepare_wait();
    if (!handle) return NULL;
    MeoTask *target = ((MeoTaskHandle *)handle)->task, *self = meo_current;
    if (!target) abort();
    for (MeoTask *p = target; p; p = p->waiting)
        if (p == self) { fputs("MEO cyclic task await\n", stderr); meo_cleanup_and_exit(); }
    *slot = target;
    ++target->refs; /* pin committed storage, never the public owner */
    meo_track_value(guard, slot, meo_task_release, NULL);
    if (!target->finished) {
        self->waiting = target;
        if (target->last) target->last->wait_next = self; else target->first = self;
        target->last = self;
        meo_task_park();
        if (self->cancelled_wait) { self->cancelled_wait = 0; return NULL; }
    }
    if (target->co.error) {
        target->observed = 1;
        meo_pending_exception = meo_deliver_error(target, site);
        meo_debug_exception_hook(meo_pending_exception, 1);
        meo_exception_jump();
    }
    return target;
}
static int meo_task_invoke(void) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(__builtin_frame_address(0), &info, sizeof(info)) || !info.AllocationBase) {
        fputs("MEO cannot determine fiber stack bounds\n", stderr); meo_cleanup_and_exit();
    }
    uintptr_t bottom = (uintptr_t)info.AllocationBase;
#else
    uintptr_t bottom = (uintptr_t)meo_current->stack.bottom;
#endif
    meo_current->stack_floor = bottom + 65536;
    meo_current->body(meo_current->environment.object, meo_current->result);
    return 0;
}
static void meo_task_entry(void) {
#ifdef MEO_TASK_ASAN
    __sanitizer_finish_switch_fiber(NULL, &meo_scheduler_stack.bottom, &meo_scheduler_stack.size);
#endif
    MeoTask *task = meo_current;
    int status;
    meo_co_run(meo_task_invoke, &status);
    if (!meo_co_complete(&task->co)) abort();
    meo_stack_switch(&task->stack, &meo_scheduler_stack, 1);
    abort();
}
static void meo_task_dispatch(MeoTask *root_task);
#ifndef MEO_ISOLATES
static int meo_task_schedule(MeoTaskBody main_body) {
    if (!meo_configure_scheduler()) return EXIT_FAILURE;
    MeoTask root = {0};
    int status = EXIT_FAILURE;
#ifdef _WIN32
    meo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!meo_scheduler_stack) { fputs("MEO scheduler initialization failed\n", stderr); return EXIT_FAILURE; }
#endif
    if (!meo_reserve_emergency_awaits()) goto done;
    if (!meo_stack_init(&root, "MEO main stack allocation failed\n")) goto done;
    if (!meo_co_init(&root.co)) abort();
    root.body = main_body; root.result = &status;
    meo_task_queue(&root, 0);
    while (meo_ready) meo_task_dispatch(&root);
    if (meo_live_stacks || meo_active_runtime->stack_charge_kib || meo_process_stacks ||
        meo_process_charge_kib || !meo_co_shutdown()) abort();
done:
    meo_release_emergency_awaits();
#ifdef _WIN32
    if (!ConvertFiberToThread()) { fputs("MEO scheduler shutdown failed\n", stderr); return EXIT_FAILURE; }
#endif
    return meo_active_runtime->coroutine_fatal ? EXIT_FAILURE : status;
}
#endif
static void meo_task_dispatch(MeoTask *root_task) {
    MeoTask *task = meo_current = meo_ready;
#ifdef MEO_DEBUG_TASKS
    if (task == root_task && !task->debug_id)
        task->debug_id = task->debug_isolate = meo_debug_task_id();
    if (!task->debug_link.previous) meo_debug_link_task(task, 5);
    task->debug_link.words[6] = 0;
#endif
    meo_ready = task->next;
    if (!meo_ready) meo_tail = NULL;
    task->queued = 0; task->next = NULL;
    meo_ticks = 0; meo_turn = clock();
    if (!meo_co_enter(&task->co)) abort();
    meo_stack_switch(&meo_scheduler_stack, &task->stack, 0);
#ifdef MEO_DEBUG_TASKS
    meo_active_runtime->debug_tasks[0] = 0;
#endif
    meo_current = NULL;
    if (task->co.phase == MEO_CO_SUSPENDED) return;
    if (!meo_co_finish(&task->co) || !meo_co_retire(&task->co)) abort();
#ifdef _WIN32
    DeleteFiber(task->stack);
#else
#ifdef MEO_TASK_TSAN
    __tsan_destroy_fiber(task->stack.fiber);
#endif
    if (munmap(task->stack.mapping, task->stack.length)) abort();
#endif
    meo_stack_refund(task);
    task->finished = 1;
#ifdef MEO_DEBUG_TASKS
    meo_debug_task_finish(task);
#endif
    meo_task_wake(task, task->co.outcome != MEO_CO_NORMAL);
    if (task == root_task || meo_active_runtime->coroutine_fatal) {
        for (MeoCoroutineState *co = meo_active_runtime->coroutines; co; co = co->next)
            meo_task_cancel((MeoTask *)co);
    }
    if (task != root_task) meo_task_retire(task);
}
