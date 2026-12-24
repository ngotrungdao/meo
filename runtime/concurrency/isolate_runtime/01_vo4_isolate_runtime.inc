#ifndef VO4_ISOLATE_LIMIT
#define VO4_ISOLATE_LIMIT 256
#endif
#ifndef VO4_WORKERS
#define VO4_WORKERS 0
#endif
#ifndef VO4_SHUTDOWN_WARNING_MS
#define VO4_SHUTDOWN_WARNING_MS 5000
#endif
#if VO4_ISOLATE_LIMIT < 1 || VO4_WORKERS < 0 || VO4_SHUTDOWN_WARNING_MS < 1
#error Invalid isolate pool limits
#endif
#ifdef _WIN32
typedef HANDLE VoThread;
static SRWLOCK vo_pool_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE vo_pool_condition = CONDITION_VARIABLE_INIT;
static void vo_lock(void) { AcquireSRWLockExclusive(&vo_pool_lock); }
static void vo_unlock(void) { ReleaseSRWLockExclusive(&vo_pool_lock); }
static void vo_signal(void) { WakeAllConditionVariable(&vo_pool_condition); }
static void vo_wait(void) {
    if (!SleepConditionVariableSRW(&vo_pool_condition, &vo_pool_lock, INFINITE, 0)) abort();
}
static unsigned vo_cpu_count(void) { SYSTEM_INFO info; GetSystemInfo(&info); return info.dwNumberOfProcessors; }
static uint64_t vo_millis(void) { return GetTickCount64(); }
static void vo_platform_wait_ms(unsigned ms) {
    if (!SleepConditionVariableSRW(&vo_pool_condition, &vo_pool_lock, ms, 0) && GetLastError() != ERROR_TIMEOUT) abort();
}
#else
#include <pthread.h>
#include <errno.h>
typedef pthread_t VoThread;
static pthread_mutex_t vo_pool_lock = PTHREAD_MUTEX_INITIALIZER;
#if defined(VO4_ASYNC_OPERATIONS) && !defined(__APPLE__)
static pthread_cond_t vo_pool_condition;
static void vo_init_condition(void) {
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) || pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) ||
        pthread_cond_init(&vo_pool_condition, &attr) || pthread_condattr_destroy(&attr)) abort();
}
#else
static pthread_cond_t vo_pool_condition = PTHREAD_COND_INITIALIZER;
#endif
static void vo_lock(void) { if (pthread_mutex_lock(&vo_pool_lock)) abort(); }
static void vo_unlock(void) { if (pthread_mutex_unlock(&vo_pool_lock)) abort(); }
static void vo_signal(void) { if (pthread_cond_broadcast(&vo_pool_condition)) abort(); }
static void vo_wait(void) { if (pthread_cond_wait(&vo_pool_condition, &vo_pool_lock)) abort(); }
static unsigned vo_cpu_count(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (unsigned)n : 1; }
static uint64_t vo_millis(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) abort();
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
static void vo_platform_wait_ms(unsigned ms) {
#if defined(VO4_ASYNC_OPERATIONS) && defined(__APPLE__)
    struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
    int rc = pthread_cond_timedwait_relative_np(&vo_pool_condition, &vo_pool_lock, &delay);
#else
    struct timespec end;
#ifdef VO4_ASYNC_OPERATIONS
    if (clock_gettime(CLOCK_MONOTONIC, &end)) abort();
#else
    if (clock_gettime(CLOCK_REALTIME, &end)) abort();
#endif
    end.tv_nsec += (ms % 1000) * 1000000L;
    end.tv_sec += ms / 1000 + end.tv_nsec / 1000000000L;
    end.tv_nsec %= 1000000000L;
    int rc = pthread_cond_timedwait(&vo_pool_condition, &vo_pool_lock, &end);
#endif
    if (rc && rc != ETIMEDOUT) abort();
}
#endif
/* Infinite waits use UINT64_MAX. Finite delays saturate below it. */
static uint64_t vo_deadline_after(uint64_t delay) {
    uint64_t now = vo_millis();
    return delay >= UINT64_MAX - now ? UINT64_MAX - 1 : now + delay;
}
static void vo_wait_ms(uint64_t delay) {
    vo_platform_wait_ms(delay > INT32_MAX ? INT32_MAX : (unsigned)delay);
}
typedef struct VoIsolate VoIsolate;
typedef struct {
    VoThread thread;
    VoIsolate *head, *tail;
} VoWorker;
struct VoIsolate {
    VoRuntimeState runtime;
#ifdef VO4_ASYNC_OPERATIONS
    struct VoIoBudget *io_budget;
    struct VoIoLifetime *releases;
    size_t retiring;
#endif
    VoProgramStatics statics;
    VoTask root, *ready, *tail, *proxy;
#ifdef VO4_CHANNELS
    VoChannelQueue deliveries;
#endif
    VoWorker *worker;
    VoIsolate *parent, *children, *sibling, *next;
    int queued, done, stop, started, drained;
};
static VO4_RUNTIME_THREAD_LOCAL VoIsolate *vo_isolate;
static VoWorker *vo_workers;
static unsigned vo_worker_count, vo_worker_limit, vo_next_worker;
static size_t vo_isolate_count;
static int vo_closing, vo_shutdown_requested;
static int vo_isolate_stopping(void) {
    return __atomic_load_n(&vo_isolate->stop, __ATOMIC_ACQUIRE) ||
           __atomic_load_n(&vo_shutdown_requested, __ATOMIC_ACQUIRE);
}
/* Only queue links, admission, stop requests and completion cross threads.
   The owning worker alone mutates coroutine state and waiter lists. */
static void vo_notify_locked(VoIsolate *job) {
    if (job->queued || job->done) return;
    job->queued = 1;
    VoWorker *worker = job->worker;
    if (worker) {
        if (worker->tail) worker->tail->next = job; else worker->head = job;
        worker->tail = job;
    }
    vo_signal();
}

