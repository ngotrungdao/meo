#ifndef MEO_ISOLATE_LIMIT
#define MEO_ISOLATE_LIMIT 256
#endif
#ifndef MEO_WORKERS
#define MEO_WORKERS 0
#endif
#ifndef MEO_SHUTDOWN_WARNING_MS
#define MEO_SHUTDOWN_WARNING_MS 5000
#endif
#if MEO_ISOLATE_LIMIT < 1 || MEO_WORKERS < 0 || MEO_SHUTDOWN_WARNING_MS < 1
#error Invalid isolate pool limits
#endif
#ifdef _WIN32
typedef HANDLE MeoThread;
static SRWLOCK meo_pool_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE meo_pool_condition = CONDITION_VARIABLE_INIT;
static void meo_lock(void) { AcquireSRWLockExclusive(&meo_pool_lock); }
static void meo_unlock(void) { ReleaseSRWLockExclusive(&meo_pool_lock); }
static void meo_signal(void) { WakeAllConditionVariable(&meo_pool_condition); }
static void meo_wait(void) {
    if (!SleepConditionVariableSRW(&meo_pool_condition, &meo_pool_lock, INFINITE, 0)) abort();
}
static unsigned meo_cpu_count(void) { SYSTEM_INFO info; GetSystemInfo(&info); return info.dwNumberOfProcessors; }
static uint64_t meo_millis(void) { return GetTickCount64(); }
static void meo_platform_wait_ms(unsigned ms) {
    if (!SleepConditionVariableSRW(&meo_pool_condition, &meo_pool_lock, ms, 0) && GetLastError() != ERROR_TIMEOUT) abort();
}
#else
#include <pthread.h>
#include <errno.h>
typedef pthread_t MeoThread;
static pthread_mutex_t meo_pool_lock = PTHREAD_MUTEX_INITIALIZER;
#if defined(MEO_ASYNC_OPERATIONS) && !defined(__APPLE__)
static pthread_cond_t meo_pool_condition;
static void meo_init_condition(void) {
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) || pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) ||
        pthread_cond_init(&meo_pool_condition, &attr) || pthread_condattr_destroy(&attr)) abort();
}
#else
static pthread_cond_t meo_pool_condition = PTHREAD_COND_INITIALIZER;
#endif
static void meo_lock(void) { if (pthread_mutex_lock(&meo_pool_lock)) abort(); }
static void meo_unlock(void) { if (pthread_mutex_unlock(&meo_pool_lock)) abort(); }
static void meo_signal(void) { if (pthread_cond_broadcast(&meo_pool_condition)) abort(); }
static void meo_wait(void) { if (pthread_cond_wait(&meo_pool_condition, &meo_pool_lock)) abort(); }
static unsigned meo_cpu_count(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? (unsigned)n : 1; }
static uint64_t meo_millis(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) abort();
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
static void meo_platform_wait_ms(unsigned ms) {
#if defined(MEO_ASYNC_OPERATIONS) && defined(__APPLE__)
    struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
    int rc = pthread_cond_timedwait_relative_np(&meo_pool_condition, &meo_pool_lock, &delay);
#else
    struct timespec end;
#ifdef MEO_ASYNC_OPERATIONS
    if (clock_gettime(CLOCK_MONOTONIC, &end)) abort();
#else
    if (clock_gettime(CLOCK_REALTIME, &end)) abort();
#endif
    end.tv_nsec += (ms % 1000) * 1000000L;
    end.tv_sec += ms / 1000 + end.tv_nsec / 1000000000L;
    end.tv_nsec %= 1000000000L;
    int rc = pthread_cond_timedwait(&meo_pool_condition, &meo_pool_lock, &end);
#endif
    if (rc && rc != ETIMEDOUT) abort();
}
#endif
/* Infinite waits use UINT64_MAX. Finite delays saturate below it. */
static uint64_t meo_deadline_after(uint64_t delay) {
    uint64_t now = meo_millis();
    return delay >= UINT64_MAX - now ? UINT64_MAX - 1 : now + delay;
}
static void meo_wait_ms(uint64_t delay) {
    meo_platform_wait_ms(delay > INT32_MAX ? INT32_MAX : (unsigned)delay);
}
typedef struct MeoIsolate MeoIsolate;
typedef struct {
    MeoThread thread;
    MeoIsolate *head, *tail;
} MeoWorker;
struct MeoIsolate {
    MeoRuntimeState runtime;
#ifdef MEO_ASYNC_OPERATIONS
    struct MeoIoBudget *io_budget;
    struct MeoIoLifetime *releases;
    size_t retiring;
#endif
    MeoProgramStatics statics;
    MeoTask root, *ready, *tail, *proxy;
#ifdef MEO_CHANNELS
    MeoChannelQueue deliveries;
#endif
    MeoWorker *worker;
    MeoIsolate *parent, *children, *sibling, *next;
    int queued, done, stop, started, drained;
};
static MEO_RUNTIME_THREAD_LOCAL MeoIsolate *meo_isolate;
static MeoWorker *meo_workers;
static unsigned meo_worker_count, meo_worker_limit, meo_next_worker;
static size_t meo_isolate_count;
static int meo_closing, meo_shutdown_requested;
static int meo_isolate_stopping(void) {
    return __atomic_load_n(&meo_isolate->stop, __ATOMIC_ACQUIRE) ||
           __atomic_load_n(&meo_shutdown_requested, __ATOMIC_ACQUIRE);
}
/* Only queue links, admission, stop requests and completion cross threads.
   The owning worker alone mutates coroutine state and waiter lists. */
static int meo_enqueue_locked(MeoIsolate *job) {
    if (job->queued || job->done) return 0;
    job->queued = 1;
    MeoWorker *worker = job->worker;
    if (worker) {
        if (worker->tail) worker->tail->next = job; else worker->head = job;
        worker->tail = job;
    }
    return 1;
}
static void meo_notify_locked(MeoIsolate *job) {
    if (meo_enqueue_locked(job)) meo_signal();
}
