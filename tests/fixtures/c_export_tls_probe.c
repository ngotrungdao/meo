#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

static int fail_key_create, fail_set;

static int test_key_create(pthread_key_t *key, void (*destructor)(void *)) {
    return fail_key_create ? EAGAIN : pthread_key_create(key, destructor);
}

static int test_setspecific(pthread_key_t key, const void *value) {
    if (fail_set) {
        fail_set = 0;
        return ENOMEM;
    }
    return pthread_setspecific(key, value);
}

#ifndef __TINYC__
#define __TINYC__ 1
#endif
#define pthread_key_create test_key_create
#define pthread_setspecific test_setspecific
#define VO4_LIBRARY_RUNTIME
#include "library.c"

int main(int argc, char **argv) {
    (void)argv;
    VoLibraryContext sentinel, *context = &sentinel;
    if (argc > 1) {
        fail_key_create = 1;
        if (vo_library_context_create(&context) != VO4_LIBRARY_PLATFORM_ERROR ||
            context != &sentinel ||
            vo_library_context_create(&context) != VO4_LIBRARY_PLATFORM_ERROR)
            return 1;
        fail_key_create = 0;
        if (vo_library_context_create(&context) != VO4_LIBRARY_OK ||
            vo_library_context_destroy(context) != VO4_LIBRARY_OK)
            return 9;
        return 0;
    }
    int create_status = vo_library_context_create(&context);
    if (create_status != VO4_LIBRARY_OK) {
        fprintf(stderr, "context_create failed: %d\n", create_status);
        return 2;
    }
    fail_set = 1;
    if (vo_library_context_enter(context) != VO4_LIBRARY_PLATFORM_ERROR ||
        vo_library_context_enter(context) != VO4_LIBRARY_OK)
        return 3;
    VoLibraryContext *reentrant = &sentinel;
    if (vo_library_context_create(&reentrant) != VO4_LIBRARY_REENTRANT ||
        reentrant != &sentinel)
        return 10;
    vo_library_context_leave(context);
    pid_t child = fork();
    if (child < 0)
        return 5;
    if (!child) {
        struct rlimit limit = {0, 0};
        if (setrlimit(RLIMIT_CORE, &limit) || vo_library_context_enter(context))
            _exit(6);
        fail_set = 1;
        vo_library_context_leave(context);
        _exit(7);
    }
    int status;
    if (waitpid(child, &status, 0) != child || !WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT)
        return 8;
    fail_set = 1;
    if (vo_library_context_destroy(context) != VO4_LIBRARY_PLATFORM_ERROR ||
        vo_library_context_destroy(context) != VO4_LIBRARY_OK)
        return 4;
    return 0;
}
