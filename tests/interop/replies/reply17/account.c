#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif
typedef struct {
    int (*cb)(uint64_t, uint64_t, int64_t *);
    uint64_t ticket, id;
} Foreign;

#ifdef _WIN32
static DWORD WINAPI wrong_thread(void *arg)
#else
static void *wrong_thread(void *arg)
#endif
{
    Foreign *f = arg;
    int64_t out = 91;
    if (f->cb(f->ticket, f->id, &out) != 1 || out != 91) abort();
    return 0;
}

/* A deliberately nonconforming caller. No Meo pointer crosses threads. */
static void probe_foreign(int (*cb)(uint64_t, uint64_t, int64_t *), uint64_t ticket, uint64_t id) {
    Foreign f = {cb, ticket, id};
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, wrong_thread, &f, 0, NULL);
    if (!thread || WaitForSingleObject(thread, 3000) != WAIT_OBJECT_0 || !CloseHandle(thread)) abort();
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, wrong_thread, &f) || pthread_join(thread, NULL)) abort();
#endif
}

#define REPLY_PROBE
#include "provider.c"

static void verify_final(void) {
    if (opened != released || meo_reply_current || live_count || total_allocations != total_frees) abort();
    fprintf(stderr, "owners %d releases %d pending 0\n", opened, released);
}

int main(int argc, char **argv) {
    if (atexit(verify_final)) return 91;
    if (argc == 2 && (!strcmp(argv[1], "unicode") || !strcmp(argv[1], "overflow"))) {
        fault = !strcmp(argv[1], "unicode") ? 1 : 2;
        argv[1] = "count";
    }
    return run_program(argc, argv);
}
