#include <time.h>
#ifdef _WIN32
#include <windows.h>
typedef void *VoStack;
#else
#include <sys/mman.h>
#include <unistd.h>
#ifdef __APPLE__
#if !defined(__aarch64__) || defined(__arm64e__)
#error Task stacks require non-arm64e Apple Silicon on macOS
#endif
typedef struct { uint64_t x[10], fp, lr, sp, fpcr, fpsr, pad, d[8]; } VoMachine;
void vo_stack_swap(VoMachine *, VoMachine *);
__asm__(".text\n.p2align 2\n.globl _vo_stack_swap\n_vo_stack_swap:\n"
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
typedef ucontext_t VoMachine;
#else
#error No task stack backend for this target
#endif
#ifdef __has_feature
#if __has_feature(address_sanitizer)
#define VO_TASK_ASAN 1
#elif __has_feature(thread_sanitizer)
#define VO_TASK_TSAN 1
#endif
#endif
#if defined(VO_TASK_ASAN) || defined(__SANITIZE_ADDRESS__)
#include <sanitizer/common_interface_defs.h>
#define VO_TASK_ASAN 1
#endif
#ifdef VO_TASK_TSAN
#include <sanitizer/tsan_interface.h>
#endif
typedef struct {
    VoMachine machine; void *mapping, *fake; const void *bottom; size_t size, length;
#ifdef VO_TASK_TSAN
    void *fiber;
#endif
} VoStack;
#endif
typedef struct VoTask VoTask;
typedef struct { VoObject header; VoTask *task; } VoTaskHandle;
typedef void (*VoTaskBody)(VoObject *, void *);
struct VoTask {
    VoCoroutineState co;
    VoStack stack;
    uintptr_t stack_floor;
    size_t charge_kib;
    VoTask *next, *waiting, *first, *last, *wait_next;
#ifdef VO4_ASYNC_OPERATIONS
    struct VoIoWait *io_wait;
#endif
#ifdef VO4_CHANNELS
    struct VoChannelOp *channel_wait;
#endif
    VoTaskBody body;
    VoOwner environment;
    void *result;
    void (*drop)(void *);
    size_t refs;
    uint64_t cleanup_ticks;
    unsigned atomic_depth;
#ifdef VO4_RUNTIME_VALIDATE
    clock_t atomic_start;
#endif
    int queued, finished, observed, cancelled_wait;
#ifdef VO4_ISOLATES
    struct VoIsolate *child;
    VoHeap child_heap;
    char failure[128];
#endif
#ifdef VO4_RUNTIME_VALIDATE
    VoDebugOwnerStack roots;
#endif
};
static VO4_RUNTIME_THREAD_LOCAL VoStack vo_scheduler_stack;
#if defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE)
#define VO_STACK_INITIAL_KIB 16
#define VO_STACK_DEFAULT_BUDGET_KIB 1024
#elif defined(__ANDROID__) || defined(VO4_IOS_APP) || defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
#define VO_STACK_INITIAL_KIB 32
#define VO_STACK_DEFAULT_BUDGET_KIB 16384
#else
#define VO_STACK_INITIAL_KIB 64
#define VO_STACK_DEFAULT_BUDGET_KIB 65536
#endif
#ifndef VO4_TASK_STACK_MAX_KIB
#define VO4_TASK_STACK_MAX_KIB 1024
#endif
#if VO4_TASK_STACK_MAX_KIB < 128 || VO4_TASK_STACK_MAX_KIB % 64 || VO4_TASK_STACK_MAX_KIB > (SIZE_MAX - 131072) / 1024
#error VO4_TASK_STACK_MAX_KIB must be a multiple of 64 and at least 128
#endif
#define VO_STACK_BYTES ((size_t)VO4_TASK_STACK_MAX_KIB * 1024)
#ifndef VO4_TASK_STACK_CHARGE_KIB
#define VO4_TASK_STACK_CHARGE_KIB VO_STACK_DEFAULT_BUDGET_KIB
#endif
#ifndef VO4_PROCESS_STACK_CHARGE_KIB
#define VO4_PROCESS_STACK_CHARGE_KIB VO_STACK_DEFAULT_BUDGET_KIB
#endif
#if VO4_TASK_STACK_CHARGE_KIB < 1 || VO4_PROCESS_STACK_CHARGE_KIB < 1 || VO4_TASK_STACK_CHARGE_KIB > SIZE_MAX || VO4_PROCESS_STACK_CHARGE_KIB > SIZE_MAX
#error Invalid charged stack budget
#endif
#ifndef VO4_TASK_STACK_BUDGET_MIB
#define VO4_TASK_STACK_BUDGET_MIB 256
#endif
#ifndef VO4_PROCESS_STACK_BUDGET_MIB
#define VO4_PROCESS_STACK_BUDGET_MIB VO4_TASK_STACK_BUDGET_MIB
#endif
#if VO4_TASK_STACK_BUDGET_MIB < 1 || VO4_TASK_STACK_BUDGET_MIB > SIZE_MAX / 1048576 || VO4_PROCESS_STACK_BUDGET_MIB < 1 || VO4_PROCESS_STACK_BUDGET_MIB > SIZE_MAX / 1048576
#error Invalid stack reservation budget
#endif
#define vo_live_stacks (vo_active_runtime->live_stacks)
static VO4_RUNTIME_THREAD_LOCAL VoTask *vo_current, *vo_ready, *vo_tail;
#ifdef VO4_ISOLATES
static void vo_isolate_cancel(VoTask *task);
#ifdef VO4_ASYNC_OPERATIONS
static void vo_io_unwait(VoTask *task);
#endif
#ifdef VO4_CHANNELS
static void vo_channel_cancel(VoTask *task);
static void vo_channel_collect(void);
#endif
static void vo_lock(void);
static void vo_unlock(void);
#endif
static size_t vo_process_stacks, vo_process_charge_kib;
static const char *vo_stack_charge(VoTask *task, size_t wanted) {
    size_t delta = wanted - task->charge_kib;
    int initial = !task->charge_kib;
    const char *error = NULL;
#ifdef VO4_ISOLATES
    vo_lock();
#endif
    if (initial && (vo_live_stacks >= (size_t)VO4_TASK_STACK_BUDGET_MIB * 1024 / VO4_TASK_STACK_MAX_KIB ||
                    vo_process_stacks >= (size_t)VO4_PROCESS_STACK_BUDGET_MIB * 1024 / VO4_TASK_STACK_MAX_KIB))
        error = "VO4 task stack budget exhausted\n";
    else if (delta > VO4_TASK_STACK_CHARGE_KIB - vo_active_runtime->stack_charge_kib)
        error = "VO4 isolate stack charge exhausted\n";
    else if (delta > VO4_PROCESS_STACK_CHARGE_KIB - vo_process_charge_kib)
        error = "VO4 process stack charge exhausted\n";
    else {
        if (initial) { ++vo_live_stacks; ++vo_process_stacks; }
        vo_active_runtime->stack_charge_kib += delta;
        vo_process_charge_kib += delta;
        task->charge_kib = wanted;
    }
#ifdef VO4_ISOLATES
    vo_unlock();
#endif
    return error;
}
static void vo_stack_refund(VoTask *task) {
#ifdef VO4_ISOLATES
    vo_lock();
#endif
    if (!vo_live_stacks || !vo_process_stacks || !task->charge_kib ||
        vo_active_runtime->stack_charge_kib < task->charge_kib || vo_process_charge_kib < task->charge_kib) abort();
    --vo_live_stacks; --vo_process_stacks;
    vo_active_runtime->stack_charge_kib -= task->charge_kib;
    vo_process_charge_kib -= task->charge_kib;
    task->charge_kib = 0;
#ifdef VO4_ISOLATES
    vo_unlock();
#endif
}
/* Measure a real callee frame, not an ASan fake-stack local. */
static __attribute__((noinline)) void vo_task_check_stack(void) {
    uintptr_t frame = (uintptr_t)__builtin_frame_address(0);
    if (frame <= vo_current->stack_floor) {
        if (!vo_active_runtime->coroutine_fatal)
            fputs("VO4 task stack capacity exhausted\n", stderr);
        vo_co_unwind(VO_CO_FATAL);
    }
    uintptr_t top = vo_current->stack_floor - 65536 + VO_STACK_BYTES;
    if (frame >= top || vo_active_runtime->coroutine_fatal) return;
    /* High-water estimate, including 8 KiB slack, rounded up in 16 KiB units. */
    size_t wanted = ((top - frame + 8192 + 16383) / 16384) * 16;
    if (wanted <= vo_current->charge_kib) return;
    const char *error = vo_stack_charge(vo_current, wanted);
    if (error) { fputs(error, stderr); vo_co_unwind(VO_CO_FATAL); }
}
static VO4_RUNTIME_THREAD_LOCAL unsigned vo_ticks;
static VO4_RUNTIME_THREAD_LOCAL clock_t vo_turn;
static void vo_task_entry(void);
#ifdef _WIN32
static VOID WINAPI vo_task_fiber(void *unused) { (void)unused; vo_task_entry(); }
#endif
static int vo_stack_create(VoStack *stack) {
#ifdef _WIN32
    *stack = CreateFiberEx(VO_STACK_INITIAL_KIB * 1024, VO_STACK_BYTES, FIBER_FLAG_FLOAT_SWITCH, vo_task_fiber, NULL);
    return *stack != NULL;
#else
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || page > 65536 || VO_STACK_BYTES % (size_t)page) return 0;
    stack->size = VO_STACK_BYTES;
    stack->length = stack->size + 2 * (size_t)page;
    stack->mapping = mmap(NULL, stack->length, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (stack->mapping == MAP_FAILED) return 0;
    void *base = (char *)stack->mapping + page;
    stack->bottom = base;
    if (mprotect(base, stack->size, PROT_READ | PROT_WRITE) != 0) goto failed;
#ifdef __APPLE__
    stack->machine.sp = (uintptr_t)base + stack->size - 16;
    stack->machine.fp = stack->machine.sp;
    stack->machine.lr = (uintptr_t)vo_task_entry;
    __asm__ volatile("mrs %0, fpcr" : "=r"(stack->machine.fpcr));
    __asm__ volatile("mrs %0, fpsr" : "=r"(stack->machine.fpsr));
#else
    if (getcontext(&stack->machine)) goto failed;
    stack->machine.uc_stack.ss_sp = base;
    stack->machine.uc_stack.ss_size = stack->size;
    stack->machine.uc_link = NULL;
    makecontext(&stack->machine, vo_task_entry, 0);
#endif
#ifdef VO_TASK_TSAN
    stack->fiber = __tsan_create_fiber(0);
#endif
    return 1;
failed:
    if (munmap(stack->mapping, stack->length)) abort();
    return 0;
#endif
}
static int vo_stack_init(VoTask *task, const char *failure) {
    const char *error = vo_stack_charge(task, VO_STACK_INITIAL_KIB);
    if (error) { fputs(error, stderr); return 0; }
    if (vo_stack_create(&task->stack)) return 1;
    vo_stack_refund(task);
    fputs(failure, stderr);
    return 0;
}
static void vo_stack_switch(VoStack *from, VoStack *to, int final) {
#ifdef VO_TASK_ASAN
    __sanitizer_start_switch_fiber(final ? NULL : &from->fake, to->bottom, to->size);
#elif defined(VO_TASK_TSAN)
    if (!from->fiber) from->fiber = __tsan_get_current_fiber();
    __tsan_switch_to_fiber(to->fiber, 0);
#endif
#ifdef _WIN32
    SwitchToFiber(*to);
#elif defined(__APPLE__)
    vo_stack_swap(&from->machine, &to->machine);
#else
    if (swapcontext(&from->machine, &to->machine)) { perror("swapcontext"); abort(); }
#endif
#ifdef VO_TASK_ASAN
    __sanitizer_finish_switch_fiber(from->fake, NULL, NULL);
#endif
}
static void vo_task_queue(VoTask *task, int priority) {
    if (task->queued) {
        if (!priority || vo_ready == task) return;
        VoTask *prev = vo_ready;
        while (prev->next != task) prev = prev->next;
        prev->next = task->next;
        if (vo_tail == task) vo_tail = prev;
    }
    task->queued = 1;
    task->next = priority ? vo_ready : NULL;
    if (priority || !vo_tail) vo_ready = task; else vo_tail->next = task;
    if (!priority || !vo_tail) vo_tail = task;
}
static void vo_task_unwait(VoTask *task) {
    VoTask *target = task->waiting, *prev = NULL;
    if (!target) return;
    VoTask **link = &target->first;
    while (*link != task) { prev = *link; link = &prev->wait_next; }
    *link = task->wait_next;
    if (target->last == task) target->last = prev;
    task->waiting = task->wait_next = NULL;
}
static void vo_task_wake(VoTask *target, int cancelled) {
    while (target->first) {
        VoTask *waiter = target->first;
        vo_task_unwait(waiter);
        waiter->cancelled_wait = cancelled;
        vo_task_queue(waiter, 0);
    }
}
static void vo_task_release(void *slot) {
    VoTask *task = *(VoTask **)slot;
    if (--task->refs) return;
    if (!task->finished || task->queued || task->first || task->waiting) abort();
#ifdef VO4_ISOLATES
    if (task->failure[0] && !task->observed)
        fprintf(stderr, "VO4 unobserved isolate failure: %s\n", task->failure);
#endif
    if (task->co.error && !task->observed) {
        fprintf(stderr, "VO4 unobserved task exception '%s' at %s:%d\n",
                task->co.error->name, task->co.error->path, task->co.error->line);
        vo_print_trace(task->co.error);
        vo_print_awaits(&task->co.awaits, task->co.error);
    }
    vo_exception_record_drop(&task->co.error);
    if (task->drop) task->drop(task->result);
    free(task->result);
#ifdef VO4_ISOLATES
    if (task->child_heap.bytes) abort();
#endif
    free(task);
}
static void vo_task_cancel(VoTask *task) {
    if (task->finished || task->co.cancel_requested) return;
#ifdef VO4_ISOLATES
    if (task->child) { vo_isolate_cancel(task); return; }
#endif
#ifdef VO4_CHANNELS
    if (task->channel_wait) vo_channel_cancel(task);
#endif
#ifdef VO4_ASYNC_OPERATIONS
    if (task->io_wait) vo_io_unwait(task);
#endif
    task->co.cancel_requested = 1;
    vo_task_unwait(task);
    vo_task_wake(task, 1);
    if (task != vo_current) vo_task_queue(task, 1);
}
static void vo_task_destroy(VoObject *object) {
    VoTask *task = ((VoTaskHandle *)object)->task;
    if (task) { vo_task_cancel(task); vo_task_release(&task); }
}
static void vo_task_publish(VoTask *task, VoTaskHandle *handle, VoOwner *environment) {
    task->refs = 2; /* execution and public owner */
    handle->task = task;
    vo_disarm_owner(environment);
    task->environment.object = environment->object;
#ifdef VO4_RUNTIME_VALIDATE
    task->roots = (VoDebugOwnerStack){&task->environment, vo_debug_suspended_owner_stacks};
    vo_debug_suspended_owner_stacks = &task->roots;
#endif
}
static void vo_task_retire(VoTask *task) {
#ifdef VO4_RUNTIME_VALIDATE
    VoDebugOwnerStack **link = &vo_debug_suspended_owner_stacks;
    while (*link != &task->roots) link = &(*link)->next;
    *link = task->roots.next;
#endif
    vo_destroy_subtree(task->environment.object);
    task->environment.object = NULL;
    vo_task_release(&task);
}
static void vo_task_launch(VoTaskHandle *handle, VoOwner *environment, VoTaskBody body,
                           size_t size, void (*drop)(void *)) {
    if (vo_active_runtime->coroutine_fatal || vo_current->co.outcome) {
        fputs("VO4 cannot launch during task unwind\n", stderr); vo_cleanup_and_exit();
    }
    VoTask *task = calloc(1, sizeof(*task));
    if (!task || (size && !(task->result = calloc(1, size)))) {
        free(task);
        vo_out_of_memory("VO4 task allocation failed\n");
    }
    if (!vo_stack_init(task, "VO4 task stack allocation failed\n")) {
        free(task->result); free(task); vo_cleanup_and_exit();
    }
    if (!vo_co_init(&task->co)) abort();
    task->co.retain_error = 1;
    task->body = body; task->drop = drop;
    vo_task_publish(task, handle, environment);
    vo_task_queue(task, 0);
}
/* The owner stack unwinds on jumps, cancellation and exceptions. */
static void vo_atomic_leave(void *slot) {
    VoTask *task = slot;
    if (task != vo_current || !task->atomic_depth) abort();
    --task->atomic_depth;
#ifdef VO4_RUNTIME_VALIDATE
    if (!task->atomic_depth && task->atomic_start != (clock_t)-1 &&
        (double)clock() - task->atomic_start > CLOCKS_PER_SEC)
        fputs("VO4 long atomic block\n", stderr);
#endif
}
static void vo_atomic_enter(VoOwner *guard) {
#ifdef VO4_RUNTIME_VALIDATE
    if (!vo_current->atomic_depth) vo_current->atomic_start = clock();
#endif
    ++vo_current->atomic_depth;
    vo_track_value(guard, vo_current, vo_atomic_leave, NULL);
}
static void vo_require_outside_atomic(void) {
    if (vo_current->atomic_depth) {
        fputs("VO4 operation prohibited in atomic block\n", stderr);
        vo_cleanup_and_exit();
    }
}
/* Run all throwing checks before publishing a stack-backed waiter. */
static void vo_task_prepare_wait(void) {
    vo_co_checkpoint();
    vo_require_outside_atomic();
    if (vo_current->co.outcome || vo_current->co.finally_depth) {
        fputs("VO4 suspension during cleanup\n", stderr);
        vo_cleanup_and_exit();
    }
}

/* No checkpoint between registration and switching to the scheduler. */
static void vo_task_park(void) {
    VoTask *self = vo_current;
    if (!vo_co_park(&self->co)) abort();
    vo_stack_switch(&self->stack, &vo_scheduler_stack, 0);
    vo_co_checkpoint();
}

static void vo_task_yield(void) {
    vo_task_prepare_wait();
    vo_task_queue(vo_current, 0);
    vo_task_park();
}
/* Set before starting workers. One extra tick records exhaustion even at UINT32_MAX. */
static uint32_t vo_cleanup_budget;
static int vo_reserve_emergency_awaits(void) {
    VoRuntimeState *r = vo_active_runtime;
    size_t local = sizeof(((VoAwaitTrace *)0)->entries) / sizeof(VoTraceEntry);
    size_t limit = r->trace_limits.emergency_awaits;
    if (limit <= local) return 1;
    size_t slots = sizeof(r->emergency) / sizeof(r->emergency[0]);
    if (limit - local <= SIZE_MAX / sizeof(*r->await_pool) / slots) {
        r->await_capacity = (limit - local) * slots;
        r->await_pool = malloc(r->await_capacity * sizeof(*r->await_pool));
        if (r->await_pool) return 1;
    }
    fputs("VO4 emergency await storage allocation failed\n", stderr);
    return 0;
}
static void vo_release_emergency_awaits(void) {
    VoRuntimeState *r = vo_active_runtime;
    if (r->await_live) abort();
    free(r->await_pool);
    r->await_pool = r->await_free = NULL;
    r->await_capacity = r->await_used = 0;
}
static int vo_configure_scheduler(void) {
    return vo_read_limit("VO4_CLEANUP_BUDGET", 10000, &vo_cleanup_budget) &&
           vo_configure_traces(&vo_default_runtime);
}
static void vo_task_checkpoint(void) {
    vo_co_checkpoint();
    if (vo_current->co.outcome != VO_CO_CANCELLED) return;
    if (vo_current->cleanup_ticks < vo_cleanup_budget) { ++vo_current->cleanup_ticks; return; }
    if (vo_current->cleanup_ticks == vo_cleanup_budget) {
        ++vo_current->cleanup_ticks;
        fputs("VO4 task cancellation cleanup budget exhausted\n", stderr);
    }
    vo_co_unwind(VO_CO_CANCELLED);
}
static void vo_task_poll(void) {
    vo_task_checkpoint();
    if (!vo_current->atomic_depth && !vo_current->co.outcome && !vo_current->co.finally_depth &&
#ifndef VO4_ISOLATES
        vo_ready &&
#endif
        (++vo_ticks >= 256 ||
        (!(vo_ticks % 16) && clock() - vo_turn >= CLOCKS_PER_SEC / 500))) vo_task_yield();
}
/* Keep short histories inline. Only an extended delivery needs storage.
   Allocation failure truncates diagnostics without replacing the original error. */
static VoExceptionRecord *vo_deliver_error(VoTask *target, VoTraceEntry site) {
    VoExceptionRecord *error = target->co.error;
    VoAwaitTrace *trace = &vo_await_trace;
    *trace = target->co.awaits;
    size_t local = sizeof(trace->entries) / sizeof(trace->entries[0]);
    VoRuntimeState *r = vo_active_runtime;
    int emergency = error->emergency_message || error->permanent || error->pooled;
    uint32_t limit = emergency ? r->trace_limits.emergency_awaits : r->trace_limits.awaits;
    if (limit && !trace->truncated) {
        if (trace->count >= limit) trace->truncated = 1;
        else if (trace->count < local) trace->entries[trace->count++] = site;
        else if (emergency) {
            VoEmergencyAwait *node = r->await_free;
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
            VoAwaitDelivery *delivery = NULL;
            if (extra < (SIZE_MAX - sizeof(*delivery)) / sizeof(site))
                delivery = malloc(sizeof(*delivery) + (extra + 1) * sizeof(site));
            if (delivery) {
                VoExceptionRecord *origin = error->origin ? error->origin : error;
                delivery->record = *origin;
                delivery->record.origin = origin;
                delivery->record.extra_references = 0;
                ++origin->extra_references;
                for (size_t i = 0; i < extra; ++i)
                    delivery->extra[i] = ((VoAwaitDelivery *)error)->extra[i];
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
static VoTask *vo_task_await(VoObject *handle, VoOwner *guard, VoTask **slot, VoTraceEntry site) {
    vo_task_prepare_wait();
    if (!handle) return NULL;
    VoTask *target = ((VoTaskHandle *)handle)->task, *self = vo_current;
    if (!target) abort();
    for (VoTask *p = target; p; p = p->waiting)
        if (p == self) { fputs("VO4 cyclic task await\n", stderr); vo_cleanup_and_exit(); }
    *slot = target;
    ++target->refs; /* pin committed storage, never the public owner */
    vo_track_value(guard, slot, vo_task_release, NULL);
    if (!target->finished) {
        self->waiting = target;
        if (target->last) target->last->wait_next = self; else target->first = self;
        target->last = self;
        vo_task_park();
        if (self->cancelled_wait) { self->cancelled_wait = 0; return NULL; }
    }
    if (target->co.error) {
        target->observed = 1;
        vo_pending_exception = vo_deliver_error(target, site);
        vo_debug_exception_hook(vo_pending_exception, 1);
        vo_exception_jump();
    }
    return target;
}
static int vo_task_invoke(void) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION info;
    if (!VirtualQuery(__builtin_frame_address(0), &info, sizeof(info)) || !info.AllocationBase) {
        fputs("VO4 cannot determine fiber stack bounds\n", stderr); vo_cleanup_and_exit();
    }
    uintptr_t bottom = (uintptr_t)info.AllocationBase;
#else
    uintptr_t bottom = (uintptr_t)vo_current->stack.bottom;
#endif
    vo_current->stack_floor = bottom + 65536;
    vo_current->body(vo_current->environment.object, vo_current->result);
    return 0;
}
static void vo_task_entry(void) {
#ifdef VO_TASK_ASAN
    __sanitizer_finish_switch_fiber(NULL, &vo_scheduler_stack.bottom, &vo_scheduler_stack.size);
#endif
    VoTask *task = vo_current;
    int status;
    vo_co_run(vo_task_invoke, &status);
    if (!vo_co_complete(&task->co)) abort();
    vo_stack_switch(&task->stack, &vo_scheduler_stack, 1);
    abort();
}
static void vo_task_dispatch(VoTask *root_task);
#ifndef VO4_ISOLATES
static int vo_task_schedule(VoTaskBody main_body) {
    if (!vo_configure_scheduler()) return EXIT_FAILURE;
    VoTask root = {0};
    int status = EXIT_FAILURE;
#ifdef _WIN32
    vo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!vo_scheduler_stack) { fputs("VO4 scheduler initialization failed\n", stderr); return EXIT_FAILURE; }
#endif
    if (!vo_reserve_emergency_awaits()) goto done;
    if (!vo_stack_init(&root, "VO4 main stack allocation failed\n")) goto done;
    if (!vo_co_init(&root.co)) abort();
    root.body = main_body; root.result = &status;
    vo_task_queue(&root, 0);
    while (vo_ready) vo_task_dispatch(&root);
    if (vo_live_stacks || vo_active_runtime->stack_charge_kib || vo_process_stacks ||
        vo_process_charge_kib || !vo_co_shutdown()) abort();
done:
    vo_release_emergency_awaits();
#ifdef _WIN32
    if (!ConvertFiberToThread()) { fputs("VO4 scheduler shutdown failed\n", stderr); return EXIT_FAILURE; }
#endif
    return vo_active_runtime->coroutine_fatal ? EXIT_FAILURE : status;
}
#endif
static void vo_task_dispatch(VoTask *root_task) {
    VoTask *task = vo_current = vo_ready;
    vo_ready = task->next;
    if (!vo_ready) vo_tail = NULL;
    task->queued = 0; task->next = NULL;
    vo_ticks = 0; vo_turn = clock();
    if (!vo_co_enter(&task->co)) abort();
    vo_stack_switch(&vo_scheduler_stack, &task->stack, 0);
    vo_current = NULL;
    if (task->co.phase == VO_CO_SUSPENDED) return;
    if (!vo_co_finish(&task->co) || !vo_co_retire(&task->co)) abort();
#ifdef _WIN32
    DeleteFiber(task->stack);
#else
#ifdef VO_TASK_TSAN
    __tsan_destroy_fiber(task->stack.fiber);
#endif
    if (munmap(task->stack.mapping, task->stack.length)) abort();
#endif
    vo_stack_refund(task);
    task->finished = 1;
    vo_task_wake(task, task->co.outcome != VO_CO_NORMAL);
    if (task == root_task || vo_active_runtime->coroutine_fatal) {
        for (VoCoroutineState *co = vo_active_runtime->coroutines; co; co = co->next)
            vo_task_cancel((VoTask *)co);
    }
    if (task != root_task) vo_task_retire(task);
}
