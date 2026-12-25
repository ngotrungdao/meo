#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <time.h>
#else
#include <windows.h>
#endif

#define main meo_program_main
#include "program.c"
#undef main

typedef struct Worker {
    MeoLibraryContext *context;
    int index;
    int result;
} Worker;

#ifdef _WIN32
static HANDLE start_event, ready_events[2];
static int wait_for_start(Worker *worker) {
    if (!SetEvent(ready_events[worker->index]))
        return 0;
    return WaitForSingleObject(start_event, 30000) == WAIT_OBJECT_0;
}
#else
static pthread_mutex_t start_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t start_condition = PTHREAD_COND_INITIALIZER;
static int started, ready;
static int wait_for_start(Worker *worker) {
    (void)worker;
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline))
        return 0;
    deadline.tv_sec += 30;
    if (pthread_mutex_lock(&start_mutex))
        return 0;
    ++ready;
    int ok = pthread_cond_broadcast(&start_condition) == 0;
    while (!started && ok)
        ok = pthread_cond_timedwait(&start_condition, &start_mutex, &deadline) == 0;
    if (pthread_mutex_unlock(&start_mutex))
        return 0;
    return ok;
}
#endif

static void run_worker(Worker *worker) {
    if (meo_library_context_enter(worker->context) != MEO_LIBRARY_OK) {
        worker->result = 1;
        return;
    }
    if (!wait_for_start(worker)) {
        worker->result = 1;
        meo_library_context_leave(worker->context);
        return;
    }
    for (int i = 0; i < 5000; ++i) {
        if (meo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
            meo_m_5265676973747279_method_726561645f636f756e74() != i + 1) {
            worker->result = 2;
            break;
        }
    }
#ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
#endif
    if (meo_owners || meo_exception_frames || meo_pending_exception)
        worker->result = 3;
    meo_library_context_leave(worker->context);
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
    Worker workers[2] = {{0}, {0}};
    if (meo_library_context_create(&workers[0].context) != MEO_LIBRARY_OK)
        return 1;
    if (meo_library_context_create(&workers[1].context) != MEO_LIBRARY_OK) {
        meo_library_context_destroy(workers[0].context);
        return 1;
    }
    workers[1].index = 1;
#ifdef _WIN32
    HANDLE threads[2] = {NULL, NULL};
    start_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ready_events[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    ready_events[1] = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!start_event || !ready_events[0] || !ready_events[1]) {
        if (start_event) CloseHandle(start_event);
        if (ready_events[0]) CloseHandle(ready_events[0]);
        if (ready_events[1]) CloseHandle(ready_events[1]);
        meo_library_context_destroy(workers[0].context);
        meo_library_context_destroy(workers[1].context);
        return 1;
    }
    int ok = 1;
    for (int i = 0; i < 2; ++i) {
        threads[i] = CreateThread(NULL, 0, worker_entry, &workers[i], 0, NULL);
        if (!threads[i]) {
            ok = 0;
            break;
        }
    }
    if (ok && WaitForMultipleObjects(2, ready_events, TRUE, 30000) != WAIT_OBJECT_0)
        ok = 0;
    if (ok && (meo_library_context_enter(workers[0].context) != MEO_LIBRARY_BUSY ||
               meo_library_context_destroy(workers[0].context) != MEO_LIBRARY_BUSY))
        ok = 0;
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
    if (!CloseHandle(ready_events[0]))
        ok = 0;
    if (!CloseHandle(ready_events[1]))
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
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline))
        ok = 0;
    else
        deadline.tv_sec += 30;
    while (ok && ready < count)
        if (pthread_cond_timedwait(&start_condition, &start_mutex, &deadline))
            ok = 0;
    if (ok && (meo_library_context_enter(workers[0].context) != MEO_LIBRARY_BUSY ||
               meo_library_context_destroy(workers[0].context) != MEO_LIBRARY_BUSY))
        ok = 0;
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
    if (meo_library_context_destroy(workers[0].context) != MEO_LIBRARY_OK)
        ok = 0;
    if (meo_library_context_destroy(workers[1].context) != MEO_LIBRARY_OK)
        ok = 0;
    return !ok || workers[0].result || workers[1].result;
}
