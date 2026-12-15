#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <time.h>
#else
#include <windows.h>
#endif

#define main vo_program_main
#include "program.c"
#undef main

typedef struct Worker {
    VoRuntimeState runtime;
    VoProgramStatics statics;
    int result;
} Worker;

#ifdef _WIN32
static HANDLE start_event;
static int wait_for_start(void) {
    return WaitForSingleObject(start_event, 30000) == WAIT_OBJECT_0;
}
#else
static pthread_mutex_t start_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t start_condition = PTHREAD_COND_INITIALIZER;
static int started;
static int wait_for_start(void) {
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline))
        return 0;
    deadline.tv_sec += 30;
    if (pthread_mutex_lock(&start_mutex))
        return 0;
    int ok = 1;
    while (!started && ok)
        ok = pthread_cond_timedwait(&start_condition, &start_mutex, &deadline) == 0;
    if (pthread_mutex_unlock(&start_mutex))
        return 0;
    return ok;
}
#endif

static void run_worker(Worker *worker) {
    worker->runtime.program_statics = &worker->statics;
    vo_active_runtime = &worker->runtime;
    if (!wait_for_start()) {
        worker->result = 1;
        return;
    }
    for (int i = 0; i < 5000; ++i) {
        if (vo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
            vo_m_5265676973747279_method_726561645f636f756e74() != i + 1) {
            worker->result = 2;
            break;
        }
    }
#ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(1);
#endif
    vo_cleanup_statics();
    if (vo_owners || vo_static_owners || vo_exception_frames || vo_pending_exception)
        worker->result = 3;
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_debug_live_allocations || vo_debug_live_weak_controls || vo_debug_live_weak_entries)
        worker->result = 4;
#endif
}

#ifdef _WIN32
static DWORD WINAPI worker_entry(LPVOID argument) {
    run_worker(argument);
    return 0;
}
#else
static void *worker_entry(void *argument) {
    run_worker(argument);
    return NULL;
}
#endif

int main(void) {
    Worker workers[2] = {{{0}}, {{0}}};
#ifdef _WIN32
    HANDLE threads[2] = {NULL, NULL};
    start_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!start_event)
        return 1;
    int ok = 1;
    for (int i = 0; i < 2; ++i) {
        threads[i] = CreateThread(NULL, 0, worker_entry, &workers[i], 0, NULL);
        if (!threads[i]) {
            ok = 0;
            break;
        }
    }
    if (!SetEvent(start_event))
        ok = 0;
    for (int i = 0; i < 2; ++i) {
        if (threads[i]) {
            if (WaitForSingleObject(threads[i], 30000) != WAIT_OBJECT_0)
                ok = 0;
            if (!CloseHandle(threads[i]))
                ok = 0;
        }
    }
    if (!CloseHandle(start_event))
        ok = 0;
#else
    pthread_t threads[2];
    int count = 0, ok = 1;
    for (; count < 2; ++count)
        if (pthread_create(&threads[count], NULL, worker_entry, &workers[count])) {
            ok = 0;
            break;
        }
    if (pthread_mutex_lock(&start_mutex))
        return 1;
    started = 1;
    if (pthread_cond_broadcast(&start_condition))
        ok = 0;
    if (pthread_mutex_unlock(&start_mutex))
        ok = 0;
    for (int i = 0; i < count; ++i)
        if (pthread_join(threads[i], NULL))
            ok = 0;
    if (pthread_cond_destroy(&start_condition))
        ok = 0;
    if (pthread_mutex_destroy(&start_mutex))
        ok = 0;
#endif
    return !ok || workers[0].result || workers[1].result;
}
