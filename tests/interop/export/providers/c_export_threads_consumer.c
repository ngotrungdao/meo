#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
typedef HMODULE Library;
typedef HANDLE Thread;
static Library open_library(const char *path) { return LoadLibraryA(path); }
static void *load_symbol(Library library, const char *name) { return (void *)GetProcAddress(library, name); }
static int close_library(Library library) { return FreeLibrary(library) != 0; }
static HANDLE start_event;
#else
#include <dlfcn.h>
#include <pthread.h>
typedef void *Library;
typedef pthread_t Thread;
static Library open_library(const char *path) { return dlopen(path, RTLD_NOW | RTLD_LOCAL); }
static void *load_symbol(Library library, const char *name) { return dlsym(library, name); }
static int close_library(Library library) { return dlclose(library) == 0; }
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condition = PTHREAD_COND_INITIALIZER;
static int started;
#endif

typedef struct MeoLibraryContext Context;
typedef int32_t (*Create)(Context **);
typedef int32_t (*Destroy)(Context *);
typedef int32_t (*Next)(Context *, int64_t *);
typedef struct { Context *context; Next next; int failed; } Worker;

#ifdef _WIN32
static DWORD WINAPI run_worker(void *arg) {
    Worker *worker = arg;
    if (WaitForSingleObject(start_event, INFINITE) != WAIT_OBJECT_0)
        return 1;
#else
static void *run_worker(void *arg) {
    Worker *worker = arg;
    if (pthread_mutex_lock(&mutex))
        return (void *)1;
    while (!started)
        if (pthread_cond_wait(&condition, &mutex))
            return (void *)1;
    if (pthread_mutex_unlock(&mutex))
        return (void *)1;
#endif
    for (int64_t i = 1; i <= 10000; ++i) {
        int64_t value = 0;
        if (worker->next(worker->context, &value) || value != i) {
            worker->failed = 1;
            break;
        }
    }
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    Worker workers[2] = {{0}, {0}};
    Thread threads[2];
#ifdef _WIN32
    start_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!start_event)
        return 2;
    for (int i = 0; i < 2; ++i)
        if (!(threads[i] = CreateThread(NULL, 0, run_worker, &workers[i], 0, NULL)))
            return 2;
#else
    for (int i = 0; i < 2; ++i)
        if (pthread_create(&threads[i], NULL, run_worker, &workers[i]))
            return 2;
#endif
    Library library = open_library(argv[1]);
    if (!library)
        return 3;
    Create create = (Create)load_symbol(library, "meo_p7_exports_context_create");
    Destroy destroy = (Destroy)load_symbol(library, "meo_p7_exports_context_destroy");
    Next next = (Next)load_symbol(library, "meo_p7_exports_next");
    if (!create || !destroy || !next || create(&workers[0].context) || create(&workers[1].context))
        return 4;
    workers[0].next = workers[1].next = next;
#ifdef _WIN32
    if (!SetEvent(start_event))
        return 5;
    for (int i = 0; i < 2; ++i) {
        DWORD status = 1;
        if (WaitForSingleObject(threads[i], INFINITE) != WAIT_OBJECT_0 ||
            !GetExitCodeThread(threads[i], &status) || status || !CloseHandle(threads[i]))
            return 6;
    }
    if (!CloseHandle(start_event))
        return 6;
#else
    if (pthread_mutex_lock(&mutex))
        return 5;
    started = 1;
    if (pthread_cond_broadcast(&condition) || pthread_mutex_unlock(&mutex))
        return 5;
    for (int i = 0; i < 2; ++i) {
        void *result;
        if (pthread_join(threads[i], &result) || result)
            return 6;
    }
#endif
    if (workers[0].failed || workers[1].failed ||
        destroy(workers[0].context) || destroy(workers[1].context) || !close_library(library))
        return 7;
    puts("PASS C consumer: independent contexts on pre-existing threads");
    return 0;
}
