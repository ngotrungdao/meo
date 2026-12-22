#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdlib.h>
#if defined(VO4_TEST_LIFECYCLE) && !defined(_WIN32)
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
static int fail_mutex_init;
static int probe_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attributes) {
    if (fail_mutex_init) {
        fail_mutex_init = 0;
        return EAGAIN;
    }
    return pthread_mutex_init(mutex, attributes);
}
#define pthread_mutex_init probe_mutex_init
#endif

static size_t live_blocks;
static int fail_next;

static void *probe_malloc(size_t size) {
    if (fail_next) {
        fail_next = 0;
        return NULL;
    }
    void *result = malloc(size);
    if (result)
        ++live_blocks;
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (fail_next) {
        fail_next = 0;
        return NULL;
    }
    void *result = calloc(count, size);
    if (result)
        ++live_blocks;
    return result;
}

static void probe_free(void *pointer) {
    if (pointer) {
        if (!live_blocks)
            abort();
        --live_blocks;
        free(pointer);
    }
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define main vo_program_main
#include "program.c"
#undef main

static void select_runtime(VoRuntimeState *runtime) {
#ifdef VO4_LIBRARY_RUNTIME
    if (!vo_runtime_thread_ready() || !vo_runtime_activate(runtime))
        abort();
#else
    vo_active_runtime = runtime;
#endif
}

int main(void) {
    static const VoTypeInfo type = {sizeof(VoObject)};
    VoRuntimeState contexts[2] = {{0}, {0}};
    VoOwner owners[2], weak_owners[2], list_owners[2], static_owners[2], staged;
    VoExceptionFrame frames[2];
    VoWeakControl *weak[2];
    VoObject *objects[2], *statics[2];

    for (int i = 0; i < 2; ++i) {
        select_runtime(&contexts[i]);
        objects[i] = vo_new_owner(&owners[i], &type);
        weak[i] = vo_weak_from_owner(objects[i]);
        vo_track_weak(&weak_owners[i], &weak[i]);
        VoEmbeddedList *list = vo_list_new_stored(&list_owners[i], sizeof(VoWeakEntry *),
                                                  vo_weak_entry_drop);
        VoWeakControl *entry = vo_weak_from_owner(objects[i]);
        if (vo_list_add_weak(list, &entry) != VO_EMBED_OK || entry)
            return 14;
        statics[i] = vo_new_owner(&staged, &type);
        vo_disarm_owner(&staged);
        vo_track_static_owner(&static_owners[i], statics[i]);
        vo_exception_frame_push(&frames[i], vo_owners);
        vo_process_exit_code = (uint32_t)(i + 11);
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
    }

    for (int i = 0; i < 2; ++i) {
        select_runtime(&contexts[i]);
        if (vo_owners != &list_owners[i] || vo_static_owners != &static_owners[i] ||
            vo_exception_frames != &frames[i] || vo_weak_target(weak[i]) != objects[i] ||
            vo_process_exit_code != (uint32_t)(i + 11))
            return 1;
        fail_next = 1;
        if (vo_allocate_object(&type) || fail_next || vo_weak_target(weak[i]) != objects[i])
            return 2;
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
    }

    select_runtime(&contexts[0]);
    vo_exception_frame_pop(&frames[0]);
    vo_release_owner();
    vo_release_owner();
    vo_release_owner();
    vo_cleanup_statics();
    if (vo_owners || vo_static_owners || live_blocks != 6)
        return 3;

    select_runtime(&contexts[1]);
    if (vo_static_cleanup_done || vo_weak_target(weak[1]) != objects[1] ||
        vo_static_owners != &static_owners[1] || vo_exception_frames != &frames[1])
        return 4;
#ifdef VO4_RUNTIME_VALIDATE
    vo_validate_runtime(1);
#endif
    vo_exception_frame_pop(&frames[1]);
    vo_release_owner();
    vo_release_owner();
    vo_release_owner();
    vo_cleanup_statics();
#ifdef VO4_TEST_STATICS
    {
        VoRuntimeState class_contexts[2] = {{0}, {0}};
        VoProgramStatics class_statics[2] = {{0}, {0}};
        for (int i = 0; i < 2; ++i) {
            class_contexts[i].program_statics = &class_statics[i];
            select_runtime(&class_contexts[i]);
            if (vo_m_5265676973747279_method_726561645f636f756e74() != 0 ||
                vo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
                vo_m_5265676973747279_method_726561645f636f756e74() != 1)
                return 5;
#ifdef VO4_RUNTIME_VALIDATE
            vo_validate_runtime(1);
#endif
        }
        select_runtime(&class_contexts[0]);
        if (vo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
            vo_m_5265676973747279_method_726561645f636f756e74() != 2)
            return 6;
        vo_cleanup_statics();
        select_runtime(&class_contexts[1]);
        if (vo_m_5265676973747279_method_726561645f636f756e74() != 1 ||
            vo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 7;
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
        vo_cleanup_statics();
    }
#endif
#ifdef VO4_TEST_FATAL
    {
        static VoRuntimeState fatal_contexts[2];
        static VoProgramStatics fatal_statics[2];
        static VoExceptionFrame frame;
        static jmp_buf boundary;
        for (int i = 0; i < 2; ++i) {
            fatal_contexts[i].program_statics = &fatal_statics[i];
            select_runtime(&fatal_contexts[i]);
            if (vo_m_5265676973747279_method_726561645f726f6f74() != 41)
                return 8;
        }
        select_runtime(&fatal_contexts[0]);
        vo_pending_exception = malloc(sizeof(*vo_pending_exception));
        if (!vo_pending_exception)
            return 9;
        *vo_pending_exception = (VoExceptionRecord){0};
        vo_pending_exception->payload = malloc(8);
        if (!vo_pending_exception->payload)
            return 10;
        fatal_contexts[0].fatal_boundary = &boundary;
        if (setjmp(boundary) == 0) {
            /* Match an export adapter. Fatal unwind visits the live frame
               before reaching the library boundary. */
            vo_exception_frame_push(&frame, vo_owners);
            if (setjmp(frame.target)) {
                vo_exception_frame_pop(&frame);
                if (vo_pending_exception || !fatal_contexts[0].fatal_unwinding)
                    return 14;
                vo_exception_forward();
            }
            fail_next = 1;
            vo_f_7365745f74656d706f726172795f7761746368_0();
            return 11;
        }
        fatal_contexts[0].fatal_boundary = NULL;
        if (!fatal_contexts[0].fatal_failed || fatal_contexts[0].fatal_cleanup_active ||
            vo_owners || vo_static_owners || vo_exception_frames || vo_pending_exception ||
            vo_catch_context || live_blocks != 1)
            return 12;
        select_runtime(&fatal_contexts[1]);
        if (vo_m_5265676973747279_method_726561645f636f756e74() != 1 ||
            vo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 13;
#ifdef VO4_RUNTIME_VALIDATE
        vo_validate_runtime(1);
#endif
        vo_cleanup_statics();
    }
#endif
#ifdef VO4_TEST_LIFECYCLE
    {
        static VoLibraryContext sentinel;
        static VoLibraryContext *first, *second;
        static jmp_buf boundary;
        select_runtime(&vo_default_runtime);
        first = &sentinel;
        fail_next = 1;
        if (vo_library_context_create(&first) != VO4_LIBRARY_FAILED || first != &sentinel ||
            vo_library_context_create(NULL) != VO4_LIBRARY_INVALID_ARGUMENT ||
            vo_library_context_enter(&sentinel) != VO4_LIBRARY_INVALID_ARGUMENT ||
            vo_library_context_destroy(&sentinel) != VO4_LIBRARY_INVALID_ARGUMENT)
            return 15;
#ifndef _WIN32
        fail_mutex_init = 1;
        if (vo_library_context_create(&first) != VO4_LIBRARY_PLATFORM_ERROR ||
            first != &sentinel || fail_mutex_init || live_blocks)
            return 24;
#endif
        if (vo_library_context_create(&first) != VO4_LIBRARY_OK ||
            vo_library_context_create(&second) != VO4_LIBRARY_OK)
            return 16;
        if (vo_library_lock(first) != VO4_LIBRARY_OK ||
            vo_library_context_enter(first) != VO4_LIBRARY_BUSY)
            return 17;
        vo_library_unlock(first);
        if (vo_library_context_enter(first) != VO4_LIBRARY_OK ||
            vo_library_context_enter(second) != VO4_LIBRARY_REENTRANT ||
            vo_library_context_destroy(first) != VO4_LIBRARY_REENTRANT ||
            vo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 18;
        vo_library_context_leave(first);
        if (vo_library_context_enter(second) != VO4_LIBRARY_OK ||
            vo_m_5265676973747279_method_726561645f636f756e74() != 0 ||
            vo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 19;
        vo_library_context_leave(second);
        if (vo_library_context_enter(first) != VO4_LIBRARY_OK ||
            vo_m_5265676973747279_method_726561645f636f756e74() != 1)
            return 20;
        first->runtime.fatal_boundary = &boundary;
        if (setjmp(boundary) == 0) {
            fail_next = 1;
            vo_f_7365745f74656d706f726172795f7761746368_0();
            return 21;
        }
        first->runtime.fatal_boundary = NULL;
        vo_library_context_leave(first);
        if (vo_library_context_enter(first) != VO4_LIBRARY_FAILED ||
            vo_library_context_destroy(first) != VO4_LIBRARY_OK ||
            vo_library_context_enter(second) != VO4_LIBRARY_OK ||
            vo_m_5265676973747279_method_726561645f636f756e74() != 1)
            return 22;
        vo_library_context_leave(second);
        if (vo_library_context_destroy(second) != VO4_LIBRARY_OK ||
            vo_library_context_destroy(NULL) != VO4_LIBRARY_INVALID_ARGUMENT)
            return 23;
#ifndef _WIN32
        pid_t child = fork();
        if (child < 0)
            return 25;
        if (!child) {
            struct rlimit no_core = {0, 0};
            VoLibraryContext *context = NULL;
            jmp_buf cleanup_boundary;
            if (setrlimit(RLIMIT_CORE, &no_core) ||
                vo_library_context_create(&context) != VO4_LIBRARY_OK ||
                vo_library_context_enter(context) != VO4_LIBRARY_OK)
                _exit(26);
            context->runtime.fatal_boundary = &cleanup_boundary;
            context->runtime.fatal_cleanup_active = 1;
            vo_cleanup_and_exit();
            _exit(27);
        }
        int status;
        if (waitpid(child, &status, 0) != child || !WIFSIGNALED(status) || WTERMSIG(status) != SIGABRT)
            return 28;
#endif
    }
#endif
    select_runtime(&vo_default_runtime);
    return live_blocks != 0;
}
