#if !defined(_WIN32)
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1
#endif

#include <fenv.h>
#include <stddef.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int stack_guard_control;
static volatile unsigned char stack_guard_sink;

__attribute__((noinline)) static void exhaust_alternate_stack(size_t depth) {
    volatile unsigned char block[4096];
    block[0] = (unsigned char)depth;
    block[sizeof(block) - 1] = (unsigned char)(depth + 1);
    if (depth == 32) {
        fputs("stack-guard-control: exhausted 32 alternate-stack frames\n", stderr);
        fflush(stderr);
    }
    if (depth < SIZE_MAX - 1)
        exhaust_alternate_stack(depth + 1);
    stack_guard_sink ^= block[0] ^ block[sizeof(block) - 1];
}

#ifdef MEO_PROBE_GENERATED_RUNTIME
#ifndef MEO_RUNTIME_VALIDATE
#error The generated-runtime probe requires runtime validation.
#endif
#define main meo_generated_program_main
#include "program.c"
#undef main

static MeoOwner *suspended_owners;
static MeoExceptionFrame *suspended_frames;
static MeoExceptionRecord *suspended_exception;
static MeoCatchContext *suspended_catch;
static uintptr_t runtime_stack_bottom;
static size_t limit_calls, limit_remaining;

/* ASan's fake-stack storage cannot measure remaining native stack space. */
__attribute__((noinline, no_sanitize("address", "undefined")))
int64_t meo_probe_stack_low(void) {
    volatile unsigned char marker;
    uintptr_t current = (uintptr_t)&marker;
    if (!runtime_stack_bottom || current < runtime_stack_bottom ||
        current - runtime_stack_bottom >= 1024 * 1024) {
        fputs("stack-limit probe is outside its expected alternate stack\n", stderr);
        abort();
    }
    ++limit_calls;
#ifdef MEO_PROBE_BREAK_STACK_CHECK
    if (limit_calls == 33) {
        fputs("stack-limit-control: manual check disabled\n", stderr);
        fflush(stderr);
    }
    return 0;
#else
    size_t remaining = (size_t)(current - runtime_stack_bottom);
    if (remaining > 896 * 1024)
        return 0;
    limit_remaining = remaining;
    return 1;
#endif
}

static int runtime_matches_suspension(void) {
    return meo_owners == suspended_owners && meo_exception_frames == suspended_frames &&
           meo_pending_exception == suspended_exception && meo_catch_context == suspended_catch;
}

static void record_runtime_suspension(void) {
    if (!meo_owners || !meo_exception_frames || !meo_exception_frames->previous ||
        !meo_debug_live_allocations) {
        fputs("runtime did not retain an object and nested exception frames\n", stderr);
        abort();
    }
    meo_validate_runtime(1);
    suspended_owners = meo_owners;
    suspended_frames = meo_exception_frames;
    suspended_exception = meo_pending_exception;
    suspended_catch = meo_catch_context;
}

static void run_generated_runtime(void) {
    if (meo_generated_program_main() != 0 || meo_owners || meo_exception_frames ||
        meo_pending_exception || meo_catch_context || meo_debug_live_allocations ||
        meo_debug_live_weak_controls || meo_debug_live_weak_entries) {
        fputs("generated runtime cleanup did not reach zero live state\n", stderr);
        abort();
    }
    if (limit_calls <= 32 || limit_remaining < 768 * 1024 || limit_remaining > 896 * 1024) {
        fprintf(stderr, "manual stack check failed: calls=%zu remaining=%zu\n",
                limit_calls, limit_remaining);
        abort();
    }
    meo_validate_runtime(1);
    printf("PASS generated runtime exception, finally and ownership cleanup; "
           "manual stack check: %zu calls, %zu bytes remaining\n",
           limit_calls, limit_remaining);
}
#endif

#ifdef MEO_PROBE_ASAN
#include <sanitizer/common_interface_defs.h>
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static __thread int thread_value;

__attribute__((noinline)) static int read_thread_value(void) {
    return thread_value;
}

typedef struct Probe {
    void *return_fiber;
    void *fiber;
    DWORD first_thread;
    DWORD second_thread;
    volatile int phase;
    volatile int failed;
    volatile int observed_tls;
    volatile int fresh_tls;
} Probe;

#ifdef MEO_PROBE_GENERATED_RUNTIME
static Probe *runtime_probe;

void meo_probe_suspend(void) {
    record_runtime_suspension();
    runtime_probe->phase = 4;
    SwitchToFiber(runtime_probe->return_fiber);
    if (!runtime_matches_suspension())
        abort();
    meo_validate_runtime(1);
}
#endif

static void check_exception(Probe *probe) {
    jmp_buf boundary;
    volatile int local = 41;
    if (setjmp(boundary) == 0) {
        probe->phase = 1;
        SwitchToFiber(probe->return_fiber);
        if (local != 41 || thread_value != 11 || fegetround() != FE_DOWNWARD)
            probe->failed = 1;
        longjmp(boundary, 1);
    }
    if (local != 41)
        probe->failed = 1;
}

static VOID WINAPI fiber_entry(void *argument) {
    Probe *probe = argument;
    volatile int local = 73;
    void *address = (void *)&local;
    if (stack_guard_control) {
        exhaust_alternate_stack(0);
        abort();
    }
    probe->first_thread = GetCurrentThreadId();
    if (thread_value != 11 || fesetround(FE_DOWNWARD) != 0)
        probe->failed = 1;
    check_exception(probe);
#ifdef MEO_PROBE_GENERATED_RUNTIME
    runtime_probe = probe;
    MEMORY_BASIC_INFORMATION stack_info;
    if (!VirtualQuery((void *)&local, &stack_info, sizeof(stack_info)))
        abort();
    runtime_stack_bottom = (uintptr_t)stack_info.AllocationBase;
    run_generated_runtime();
#endif
    probe->phase = 2;
    SwitchToFiber(probe->return_fiber);
    probe->second_thread = GetCurrentThreadId();
    probe->observed_tls = thread_value;
    probe->fresh_tls = read_thread_value();
    if (probe->first_thread == probe->second_thread || probe->fresh_tls != 22 ||
        fegetround() != FE_DOWNWARD ||
        local != 73 || address != (void *)&local)
        probe->failed = 1;
    probe->phase = 3;
    SwitchToFiber(probe->return_fiber);
    abort();
}

static DWORD WINAPI worker_entry(void *argument) {
    Probe *probe = argument;
    void *root = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!root)
        return 1;
    thread_value = 22;
    if (fesetround(FE_UPWARD) != 0)
        return 4;
    probe->return_fiber = root;
    SwitchToFiber(probe->fiber);
    if (probe->phase != 3 || probe->failed || thread_value != 22 ||
        fegetround() != FE_UPWARD)
        return 2;
    return ConvertFiberToThread() ? 0 : 3;
}

static int run_switch(void) {
    Probe probe = {0};
    HANDLE worker;
    DWORD result;
    thread_value = 11;
    if (fesetround(FE_UPWARD) != 0)
        return 1;
    probe.return_fiber = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!probe.return_fiber) {
        fputs("ConvertThreadToFiber failed\n", stderr);
        return 1;
    }
    probe.fiber = CreateFiberEx(64 * 1024, 1024 * 1024,
                                FIBER_FLAG_FLOAT_SWITCH, fiber_entry, &probe);
    if (!probe.fiber) {
        fputs("CreateFiberEx failed\n", stderr);
        ConvertFiberToThread();
        return 1;
    }
    SwitchToFiber(probe.fiber);
    if (probe.phase != 1 || probe.failed || thread_value != 11 ||
        fegetround() != FE_UPWARD)
        return 1;
    SwitchToFiber(probe.fiber);
#ifdef MEO_PROBE_GENERATED_RUNTIME
    if (probe.phase != 4 || probe.failed || thread_value != 11 ||
        fegetround() != FE_UPWARD || !runtime_matches_suspension()) {
        fputs("generated runtime state changed while suspended\n", stderr);
        return 1;
    }
    SwitchToFiber(probe.fiber);
#endif
    if (probe.phase != 2 || probe.failed || thread_value != 11 ||
        fegetround() != FE_UPWARD)
        return 1;
    worker = CreateThread(NULL, 0, worker_entry, &probe, 0, NULL);
    if (!worker) {
        fputs("CreateThread failed\n", stderr);
        return 1;
    }
    if (WaitForSingleObject(worker, 30000) != WAIT_OBJECT_0 ||
        !GetExitCodeThread(worker, &result) || result != 0) {
        fprintf(stderr, "worker switch failed or timed out: phase=%d failed=%d tls=%d "
                "fresh_tls=%d threads=%lu,%lu\n", probe.phase, probe.failed, probe.observed_tls,
                probe.fresh_tls,
                (unsigned long)probe.first_thread, (unsigned long)probe.second_thread);
        return 1;
    }
    CloseHandle(worker);
    DeleteFiber(probe.fiber);
    if (!ConvertFiberToThread())
        return 1;
    puts("PASS Windows fiber mechanics: same-thread setjmp, FP rounding and synchronized handoff");
    printf("TLS after migration: inline=%d fresh=%d (expected new-thread value 22)\n",
           probe.observed_tls, probe.fresh_tls);
    if (probe.observed_tls != 22)
        puts("HAZARD: resumed C frame retained a prior-thread TLS value");
    puts("NOT TESTED: longjmp across threads, overflow recovery, sanitizer integration");
    return 0;
}

static int run_guard(void) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    volatile unsigned char *page = VirtualAlloc(NULL, info.dwPageSize,
                                                 MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
    if (!page) {
        fputs("VirtualAlloc failed\n", stderr);
        return 1;
    }
    fputs("guard-control: writing protected page\n", stderr);
    fflush(stderr);
    *page = 1;
    fputs("guard-control: protected write unexpectedly succeeded\n", stderr);
    VirtualFree((void *)page, 0, MEM_RELEASE);
    return 1;
}

#else
#include <errno.h>
#include <pthread.h>
#include <sys/mman.h>
#if !defined(__APPLE__)
#include <ucontext.h>
#endif
#include <unistd.h>

#ifdef __APPLE__
#if !defined(__aarch64__) || defined(__arm64e__)
#error The experimental macOS switch probe requires non-arm64e Apple Silicon.
#endif

typedef struct MachineContext {
    uint64_t x19_to_x28[10];
    uint64_t fp, lr, sp, fpcr, fpsr, reserved;
    uint64_t d8_to_d15[8];
} MachineContext;

_Static_assert(offsetof(MachineContext, fp) == 80, "invalid fp offset");
_Static_assert(offsetof(MachineContext, sp) == 96, "invalid sp offset");
_Static_assert(offsetof(MachineContext, fpcr) == 104, "invalid fpcr offset");
_Static_assert(offsetof(MachineContext, fpsr) == 112, "invalid fpsr offset");
_Static_assert(offsetof(MachineContext, d8_to_d15) == 128, "invalid FP register offset");

void meo_probe_switch(MachineContext *from, const MachineContext *to);
void meo_probe_start(void);
int meo_probe_test_registers(void (*yield)(void));

__asm__(
    ".text\n"
    ".p2align 2\n"
    ".globl _meo_probe_switch\n"
    "_meo_probe_switch:\n"
    "stp x19, x20, [x0, #0]\n"
    "stp x21, x22, [x0, #16]\n"
    "stp x23, x24, [x0, #32]\n"
    "stp x25, x26, [x0, #48]\n"
    "stp x27, x28, [x0, #64]\n"
    "stp x29, x30, [x0, #80]\n"
    "mov x9, sp\n"
    "str x9, [x0, #96]\n"
    "mrs x9, fpcr\n"
    "str x9, [x0, #104]\n"
    "mrs x9, fpsr\n"
    "str x9, [x0, #112]\n"
    "stp d8, d9, [x0, #128]\n"
    "stp d10, d11, [x0, #144]\n"
    "stp d12, d13, [x0, #160]\n"
    "stp d14, d15, [x0, #176]\n"
    "ldp x19, x20, [x1, #0]\n"
#ifdef MEO_PROBE_BREAK_GPR
    "cmp x20, #20\n"
    "b.ne 3f\n"
    "mov x20, #0\n"
    "3:\n"
#endif
    "ldp x21, x22, [x1, #16]\n"
    "ldp x23, x24, [x1, #32]\n"
    "ldp x25, x26, [x1, #48]\n"
    "ldp x27, x28, [x1, #64]\n"
    "ldp x29, x30, [x1, #80]\n"
    "ldr x9, [x1, #104]\n"
#ifndef MEO_PROBE_BREAK_FPCR
    "msr fpcr, x9\n"
#endif
    "ldr x9, [x1, #112]\n"
#ifndef MEO_PROBE_BREAK_FPSR
    "msr fpsr, x9\n"
#endif
    "ldp d8, d9, [x1, #128]\n"
    "ldp d10, d11, [x1, #144]\n"
    "ldp d12, d13, [x1, #160]\n"
    "ldp d14, d15, [x1, #176]\n"
#ifdef MEO_PROBE_BREAK_REGISTER
    "fmov d8, xzr\n"
#endif
    "ldr x9, [x1, #96]\n"
    "mov sp, x9\n"
    "ret\n"
    ".p2align 2\n"
    ".globl _meo_probe_start\n"
    "_meo_probe_start:\n"
    "mov x30, #0\n"
    "b _child_entry\n"
    ".p2align 2\n"
    ".globl _meo_probe_test_registers\n"
    "_meo_probe_test_registers:\n"
    "stp x29, x30, [sp, #-160]!\n"
    "mov x29, sp\n"
    "stp x19, x20, [sp, #16]\n"
    "stp x21, x22, [sp, #32]\n"
    "stp x23, x24, [sp, #48]\n"
    "stp x25, x26, [sp, #64]\n"
    "stp x27, x28, [sp, #80]\n"
    "stp d8, d9, [sp, #96]\n"
    "stp d10, d11, [sp, #112]\n"
    "stp d12, d13, [sp, #128]\n"
    "stp d14, d15, [sp, #144]\n"
    "mov x19, #19\n"
    "mov x20, #20\n"
    "mov x21, #21\n"
    "mov x22, #22\n"
    "mov x23, #23\n"
    "mov x24, #24\n"
    "mov x25, #25\n"
    "mov x26, #26\n"
    "mov x27, #27\n"
    "mov x28, #28\n"
    "mov x9, #108\n"
    "fmov d8, x9\n"
    "mov x9, #109\n"
    "fmov d9, x9\n"
    "mov x9, #110\n"
    "fmov d10, x9\n"
    "mov x9, #111\n"
    "fmov d11, x9\n"
    "mov x9, #112\n"
    "fmov d12, x9\n"
    "mov x9, #113\n"
    "fmov d13, x9\n"
    "mov x9, #114\n"
    "fmov d14, x9\n"
    "mov x9, #115\n"
    "fmov d15, x9\n"
    "blr x0\n"
    "cmp x19, #19\n"
    "b.ne 1f\n"
    "cmp x20, #20\n"
    "b.ne 1f\n"
    "cmp x21, #21\n"
    "b.ne 1f\n"
    "cmp x22, #22\n"
    "b.ne 1f\n"
    "cmp x23, #23\n"
    "b.ne 1f\n"
    "cmp x24, #24\n"
    "b.ne 1f\n"
    "cmp x25, #25\n"
    "b.ne 1f\n"
    "cmp x26, #26\n"
    "b.ne 1f\n"
    "cmp x27, #27\n"
    "b.ne 1f\n"
    "cmp x28, #28\n"
    "b.ne 1f\n"
    "fmov x9, d8\n"
    "cmp x9, #108\n"
    "b.ne 1f\n"
    "fmov x9, d9\n"
    "cmp x9, #109\n"
    "b.ne 1f\n"
    "fmov x9, d10\n"
    "cmp x9, #110\n"
    "b.ne 1f\n"
    "fmov x9, d11\n"
    "cmp x9, #111\n"
    "b.ne 1f\n"
    "fmov x9, d12\n"
    "cmp x9, #112\n"
    "b.ne 1f\n"
    "fmov x9, d13\n"
    "cmp x9, #113\n"
    "b.ne 1f\n"
    "fmov x9, d14\n"
    "cmp x9, #114\n"
    "b.ne 1f\n"
    "fmov x9, d15\n"
    "cmp x9, #115\n"
    "b.ne 1f\n"
    "mov w0, #0\n"
    "b 2f\n"
    "1:\n"
    "mov w0, #1\n"
    "2:\n"
    "ldp x19, x20, [sp, #16]\n"
    "ldp x21, x22, [sp, #32]\n"
    "ldp x23, x24, [sp, #48]\n"
    "ldp x25, x26, [sp, #64]\n"
    "ldp x27, x28, [sp, #80]\n"
    "ldp d8, d9, [sp, #96]\n"
    "ldp d10, d11, [sp, #112]\n"
    "ldp d12, d13, [sp, #128]\n"
    "ldp d14, d15, [sp, #144]\n"
    "ldp x29, x30, [sp], #160\n"
    "ret\n"
);
#endif

typedef struct Context {
#ifdef __APPLE__
    MachineContext machine;
#else
    ucontext_t machine;
#endif
#ifdef MEO_PROBE_ASAN
    void *fake_stack;
#endif
} Context;

static Context root, child;
#ifndef MEO_PROBE_ASAN
static Context worker_root;
static Context *return_context = &root;
static pthread_t first_thread;
static int observed_tls, fresh_tls, observed_same_thread;

__attribute__((noinline)) static int still_on_first_thread(void) {
    return pthread_equal(first_thread, pthread_self());
}
#endif
static void *stack_base;
static size_t stack_size;
static const void *root_bottom;
static size_t root_size;
static int phase, failed;
static __thread int thread_value;

#ifdef __APPLE__
static int set_fp_status(int flag) {
    return feclearexcept(FE_ALL_EXCEPT) == 0 && feraiseexcept(flag) == 0;
}

static int fp_status_is(int flag) {
    return fetestexcept(FE_ALL_EXCEPT) == flag;
}
#endif

#ifdef MEO_PROBE_ASAN
static int asan_stack_control;

__attribute__((noinline, no_sanitize("undefined"))) static void corrupt_stack(void) {
    volatile char buffer[8] = {0};
    volatile int index = 8;
    fputs("asan-control: writing beyond switched-stack buffer\n", stderr);
    fflush(stderr);
    buffer[index] = 1;
}
#endif

__attribute__((noinline)) static int read_thread_value(void) {
    return thread_value;
}

static void switch_context(Context *from, Context *to, const void *bottom,
                           size_t size, int final) {
#ifdef MEO_PROBE_ASAN
    __sanitizer_start_switch_fiber(final ? NULL : &from->fake_stack, bottom, size);
#else
    (void)bottom;
    (void)size;
    (void)final;
#endif
#ifdef __APPLE__
    meo_probe_switch(&from->machine, &to->machine);
#else
    if (swapcontext(&from->machine, &to->machine) != 0) {
        perror("swapcontext");
        exit(1);
    }
#endif
#ifdef MEO_PROBE_ASAN
    __sanitizer_finish_switch_fiber(from->fake_stack, NULL, NULL);
#endif
}

#ifdef MEO_PROBE_GENERATED_RUNTIME
void meo_probe_suspend(void) {
    record_runtime_suspension();
    phase = 4;
    switch_context(&child, &root, root_bottom, root_size, 0);
    if (!runtime_matches_suspension())
        abort();
    meo_validate_runtime(1);
}
#endif

#ifdef __APPLE__
static void suspend_to_root(void) {
    switch_context(&child, &root, root_bottom, root_size, 0);
}
#endif

static void child_body(void) {
    if (stack_guard_control) {
        exhaust_alternate_stack(0);
        abort();
    }
    jmp_buf boundary;
    volatile int local = 41;
    uintptr_t address = (uintptr_t)&local;
    if (address < (uintptr_t)stack_base ||
        address >= (uintptr_t)stack_base + stack_size || thread_value != 11 ||
        fesetround(FE_DOWNWARD) != 0
#ifdef __APPLE__
        || !set_fp_status(FE_INVALID)
#endif
    )
        failed |= 1;
#ifndef MEO_PROBE_ASAN
    first_thread = pthread_self();
#endif
    if (setjmp(boundary) == 0) {
        phase = 1;
#ifdef __APPLE__
        if (meo_probe_test_registers(suspend_to_root))
            failed |= 64;
#else
        switch_context(&child, &root, root_bottom, root_size, 0);
#endif
        if (local != 41 || address != (uintptr_t)&local || thread_value != 11 ||
            fegetround() != FE_DOWNWARD
#ifdef __APPLE__
            || !fp_status_is(FE_INVALID)
#endif
        )
            failed |= 2;
        longjmp(boundary, 1);
    }
    if (local != 41)
        failed |= 4;
#ifdef MEO_PROBE_GENERATED_RUNTIME
    runtime_stack_bottom = (uintptr_t)stack_base;
    run_generated_runtime();
#endif
    phase = 2;
#ifdef MEO_PROBE_ASAN
    switch_context(&child, &root, root_bottom, root_size, 1);
#else
#ifdef __APPLE__
    if (meo_probe_test_registers(suspend_to_root))
        failed |= 64;
#else
    switch_context(&child, &root, root_bottom, root_size, 0);
#endif
    observed_tls = thread_value;
    fresh_tls = read_thread_value();
    observed_same_thread = pthread_equal(first_thread, pthread_self());
    if (still_on_first_thread() || fresh_tls != 22 || fegetround() != FE_DOWNWARD ||
        local != 41 || address != (uintptr_t)&local
#ifdef __APPLE__
        || !fp_status_is(FE_INVALID)
#endif
    )
        failed |= 8;
    phase = 3;
    switch_context(&child, return_context, NULL, 0, 1);
#endif
    abort();
}

static void (*child_body_entry)(void) = child_body;

#ifdef __APPLE__
__attribute__((used, noinline, no_sanitize("address", "undefined")))
#endif
static void child_entry(void) {
#ifdef MEO_PROBE_ASAN
    __sanitizer_finish_switch_fiber(child.fake_stack, &root_bottom, &root_size);
    if (asan_stack_control)
        corrupt_stack();
#endif
    child_body_entry();
}

#ifndef MEO_PROBE_ASAN
static void *worker_entry(void *unused) {
    (void)unused;
    thread_value = 22;
    if (fesetround(FE_UPWARD) != 0
#ifdef __APPLE__
        || !set_fp_status(FE_INEXACT)
#endif
    ) {
        failed |= 16;
        return NULL;
    }
    return_context = &worker_root;
    switch_context(&worker_root, &child, stack_base, stack_size, 0);
    if (fegetround() != FE_UPWARD
#ifdef __APPLE__
        || !fp_status_is(FE_INEXACT)
#endif
    )
        failed |= 32;
    return NULL;
}
#endif

static int run_switch(void) {
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0) {
        fputs("sysconf page size failed\n", stderr);
        return 1;
    }
    stack_size = 1024 * 1024;
    size_t total = stack_size + (size_t)page * 2;
    void *mapping = mmap(NULL, total, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mapping == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    stack_base = (char *)mapping + page;
    if (mprotect(stack_base, stack_size, PROT_READ | PROT_WRITE) != 0) {
        perror("mprotect");
        munmap(mapping, total);
        return 1;
    }
    if (fesetround(FE_UPWARD) != 0
#ifdef __APPLE__
        || !set_fp_status(FE_INEXACT)
#endif
    ) {
        fputs("fesetround failed\n", stderr);
        munmap(mapping, total);
        return 1;
    }
#ifdef __APPLE__
    uintptr_t top = ((uintptr_t)stack_base + stack_size) & ~(uintptr_t)15;
    uintptr_t *frame = (uintptr_t *)(top - 16);
    frame[0] = 0;
    frame[1] = 0;
    child.machine.fp = (uintptr_t)frame;
    child.machine.lr = (uintptr_t)meo_probe_start;
    child.machine.sp = (uintptr_t)frame;
    __asm__ volatile("mrs %0, fpcr" : "=r"(child.machine.fpcr));
    __asm__ volatile("mrs %0, fpsr" : "=r"(child.machine.fpsr));
#else
    if (getcontext(&child.machine) != 0) {
        perror("getcontext");
        munmap(mapping, total);
        return 1;
    }
    child.machine.uc_stack.ss_sp = stack_base;
    child.machine.uc_stack.ss_size = stack_size;
    child.machine.uc_link = NULL;
    makecontext(&child.machine, child_entry, 0);
#endif
    thread_value = 11;
    switch_context(&root, &child, stack_base, stack_size, 0);
    if (phase != 1 || failed || thread_value != 11 || fegetround() != FE_UPWARD
#ifdef __APPLE__
        || !fp_status_is(FE_INEXACT)
#endif
    ) {
        fprintf(stderr, "first switch failed: phase=%d flags=%d tls=%d rounding=%d expected=%d fp_status=%d\n",
                phase, failed, thread_value, fegetround(), FE_UPWARD, fetestexcept(FE_ALL_EXCEPT));
        return 1;
    }
    switch_context(&root, &child, stack_base, stack_size, 0);
#ifdef MEO_PROBE_GENERATED_RUNTIME
    if (phase != 4 || failed || thread_value != 11 || fegetround() != FE_UPWARD ||
        !runtime_matches_suspension()) {
        fputs("generated runtime state changed while suspended\n", stderr);
        return 1;
    }
    switch_context(&root, &child, stack_base, stack_size, 0);
#endif
    if (phase != 2 || failed || thread_value != 11 || fegetround() != FE_UPWARD
#ifdef __APPLE__
        || !fp_status_is(FE_INEXACT)
#endif
    ) {
        fprintf(stderr, "second switch failed: phase=%d flags=%d tls=%d rounding=%d expected=%d fp_status=%d\n",
                phase, failed, thread_value, fegetround(), FE_UPWARD, fetestexcept(FE_ALL_EXCEPT));
        return 1;
    }
#ifndef MEO_PROBE_ASAN
    pthread_t worker;
    int error = pthread_create(&worker, NULL, worker_entry, NULL);
    if (error) {
        fprintf(stderr, "pthread_create: %s\n", strerror(error));
        return 1;
    }
    error = pthread_join(worker, NULL);
    if (error) {
        fprintf(stderr, "pthread_join: %s\n", strerror(error));
        return 1;
    }
    if (phase != 3 || failed || fresh_tls != 22) {
        fprintf(stderr, "migration failed: phase=%d failed=%d tls=%d fresh=%d\n",
                phase, failed, observed_tls, fresh_tls);
        return 1;
    }
#endif
    if (munmap(mapping, total) != 0) {
        perror("munmap");
        return 1;
    }
#ifdef __APPLE__
    puts("PASS macOS arm64 candidate: independent stack, same-thread setjmp, TLS, FP state and preserved registers");
#else
    puts("PASS ucontext: independent stack, same-thread setjmp, TLS and FP rounding");
#endif
#ifndef MEO_PROBE_ASAN
    puts("PASS experimental stack handoff (not a safe migration guarantee)");
    printf("TLS after migration: inline=%d fresh=%d (expected new-thread value 22)\n",
           observed_tls, fresh_tls);
    printf("Thread identity after migration: inline_same=%d fresh_same=0\n",
           observed_same_thread);
    if (observed_tls != 22)
        puts("HAZARD: resumed C frame retained a prior-thread TLS value");
#else
    puts("NOT TESTED under sanitizers: migration");
#endif
    puts("NOT TESTED: longjmp across threads, overflow recovery, native ABI interoperability");
    return 0;
}

#ifdef MEO_PROBE_ASAN
__attribute__((noinline)) static int read_freed(volatile int *value) {
    return *value;
}

static int run_asan_control(void) {
    int *value = malloc(sizeof(*value));
    if (!value)
        return 1;
    *value = 7;
    free(value);
    return read_freed(value);
}
#endif

static int run_guard(void) {
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0)
        return 1;
    volatile unsigned char *page = mmap(NULL, (size_t)page_size, PROT_NONE,
                                         MAP_PRIVATE | MAP_ANON, -1, 0);
    if (page == MAP_FAILED) {
        perror("mmap guard");
        return 1;
    }
    fputs("guard-control: writing protected page\n", stderr);
    fflush(stderr);
    *page = 1;
    fputs("guard-control: protected write unexpectedly succeeded\n", stderr);
    munmap((void *)page, (size_t)page_size);
    return 1;
}
#endif

int main(int argc, char **argv) {
    if (argc == 1)
        return run_switch();
    if (argc == 2 && strcmp(argv[1], "guard") == 0)
        return run_guard();
    if (argc == 2 && strcmp(argv[1], "stack-guard") == 0) {
        stack_guard_control = 1;
        return run_switch();
    }
#if defined(MEO_PROBE_ASAN) && !defined(_WIN32)
    if (argc == 2 && strcmp(argv[1], "asan-control") == 0)
        return run_asan_control();
    if (argc == 2 && strcmp(argv[1], "asan-stack-control") == 0) {
        asan_stack_control = 1;
        return run_switch();
    }
#endif
    fputs("usage: coroutine-platform-probe [guard]\n", stderr);
    return 2;
}
