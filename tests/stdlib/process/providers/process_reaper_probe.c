/* Force delayed status visibility without requiring a stalled OS process. */
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#include <pthread.h>
#include <stdatomic.h>
#include <sys/wait.h>
#include <errno.h>
#include <unistd.h>

static pthread_t owner;
static atomic_int reaped, blocked;
static int fail_create = 1, started;

static int probe_create(pthread_t *thread, const pthread_attr_t *attr,
                        void *(*run)(void *), void *arg) {
    if (fail_create) return EAGAIN;
    ++started;
    return pthread_create(thread, attr, run, arg);
}

static pid_t delayed_wait(pid_t pid, int *status, int flags) {
    if (!(flags & WNOHANG)) _exit(90);
    if (pthread_equal(owner, pthread_self()) || pid == atomic_load(&blocked)) return 0;
    pid_t result = waitpid(pid, status, flags);
    if (result == pid) atomic_fetch_add(&reaped, 1);
    return result;
}
#define pthread_create probe_create
#define waitpid delayed_wait
#define main generated_main
#include "program.c"
#undef main
#undef waitpid

#undef pthread_create

static int wait_for_count(int expected) {
    struct timespec delay = {0, 1000000};
    for (int i = 0; i < 2000; ++i) {
        pthread_mutex_lock(&meo_reap_lock);
        int ready = meo_reap_reserved == (size_t)(2 - expected) &&
                    meo_reap_running == (expected != 2);
        pthread_mutex_unlock(&meo_reap_lock);
        if (ready && atomic_load(&reaped) == expected) return 1;
        nanosleep(&delay, NULL);
    }
    return 0;
}

int main(void) {
    owner = pthread_self();
    MeoChildArg cmd = {"/usr/bin/true", 13};
    MeoChildProcess *failed = (MeoChildProcess *)meoChildCreate();
    MeoProcessResult error = meo_child_stream_start(failed, &cmd, 1);
    if (!error.operation || error.code != EAGAIN || failed->pid || failed->reap) return 91;
    meoChildDrop((uint8_t *)failed);
    if (meo_reap_reserved || meo_reap_running) return 92;
    fail_create = 0;
    MeoChildProcess *children[2];
    for (int i = 0; i < 2; ++i) {
        children[i] = (MeoChildProcess *)meoChildCreate();
        if (meo_child_stream_start(children[i], &cmd, 1).operation) return 93;
        siginfo_t info = {0};
        if (meo_child_observe(children[i]->pid, 0, &info) || info.si_status) return 94;
    }
    fail_create = 1; /* No more threads available, including during destruction. */
    atomic_store(&blocked, children[0]->pid);
    for (int i = 0; i < 2; ++i) meoChildDrop((uint8_t *)children[i]);
    if (started != 1 || !wait_for_count(1)) return 95;
    atomic_store(&blocked, 0);
    if (!wait_for_count(2) || waitpid(-1, NULL, WNOHANG) != -1 || errno != ECHILD) return 96;
    puts("PASS pre-launch failure, shared reaping, stalled PID isolation and idle retirement");
    return 0;
}
