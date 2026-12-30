#include "structexports.h"
#include <stdint.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
typedef HANDLE Thread;
#else
#include <pthread.h>
typedef pthread_t Thread;
#endif

enum { COUNT = 256 };
typedef struct {
    meo_context *context;
    meo_p13_structexports_array_int32 arrays[COUNT];
    int failed;
} Worker;

#ifdef _WIN32
static DWORD WINAPI run_worker(void *arg) {
#else
static void *run_worker(void *arg) {
#endif
    Worker *worker = (Worker *)arg;
    for (int i = 0; i < COUNT; ++i)
        if (meo_p13_structexports_create_empty_array(worker->context, &worker->arrays[i])) {
            worker->failed = 1;
            break;
        }
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

static int compare_tokens(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

int main(void) {
    Worker workers[2] = {{0}, {0}};
    Thread threads[2];
    for (int i = 0; i < 2; ++i)
        if (meo_p13_structexports_context_create(&workers[i].context)) return 1;
    for (int i = 0; i < 2; ++i) {
#ifdef _WIN32
        threads[i] = CreateThread(NULL, 0, run_worker, &workers[i], 0, NULL);
        if (!threads[i]) return 2;
#else
        if (pthread_create(&threads[i], NULL, run_worker, &workers[i])) return 2;
#endif
    }
    for (int i = 0; i < 2; ++i) {
#ifdef _WIN32
        if (WaitForSingleObject(threads[i], INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(threads[i])) return 3;
#else
        if (pthread_join(threads[i], NULL)) return 3;
#endif
        if (workers[i].failed) return 4;
    }
    uint64_t tokens[2 * COUNT];
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < COUNT; ++j)
            tokens[i * COUNT + j] = workers[i].arrays[j]._token;
    qsort(tokens, 2 * COUNT, sizeof(tokens[0]), compare_tokens);
    if (!tokens[0]) return 5;
    for (int i = 1; i < 2 * COUNT; ++i)
        if (tokens[i] == tokens[i - 1]) return 5;
    for (int i = 0; i < 2; ++i) {
        if (meo_p13_structexports_array_release_int32(workers[1-i].context,
                &workers[i].arrays[0]) != MEO_INVALID_ARGUMENT) return 6;
        for (int j = 0; j < COUNT; ++j)
            if (meo_p13_structexports_array_release_int32(workers[i].context,
                    &workers[i].arrays[j])) return 7;
    }
    for (int i = 0; i < 2; ++i)
        if (meo_p13_structexports_context_destroy(workers[i].context)) return 8;
    return 0;
}
