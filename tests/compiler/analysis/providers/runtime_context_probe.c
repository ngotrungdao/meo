#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdlib.h>
#if defined(MEO_TEST_LIFECYCLE) && !defined(_WIN32)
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
#define main meo_program_main
#include "program.c"
#undef main

static void select_runtime(MeoRuntimeState *runtime) {
#ifdef MEO_LIBRARY_RUNTIME
    if (!meo_runtime_thread_ready() || !meo_runtime_activate(runtime))
        abort();
#else
    meo_active_runtime = runtime;
#endif
}

int main(void) {
    static const MeoTypeInfo type = {sizeof(MeoObject)};
    MeoRuntimeState contexts[2] = {{0}, {0}};
    MeoOwner owners[2], weak_owners[2], list_owners[2], static_owners[2], staged;
    MeoExceptionFrame frames[2];
    MeoWeakControl *weak[2];
    MeoObject *objects[2], *statics[2];

    for (int i = 0; i < 2; ++i) {
        select_runtime(&contexts[i]);
        objects[i] = meo_new_owner(&owners[i], &type);
        weak[i] = meo_weak_from_owner(objects[i]);
        meo_track_weak(&weak_owners[i], &weak[i]);
        MeoEmbeddedList *list = meo_list_new_stored(&list_owners[i], sizeof(MeoWeakEntry *),
                                                  meo_weak_entry_drop);
        MeoWeakControl *entry = meo_weak_from_owner(objects[i]);
        if (meo_list_add_weak(list, &entry) != MEO_EMBED_OK || entry)
            return 14;
        statics[i] = meo_new_owner(&staged, &type);
        meo_disarm_owner(&staged);
        meo_track_static_owner(&static_owners[i], statics[i]);
        meo_exception_frame_push(&frames[i], meo_owners);
        meo_process_exit_code = (uint32_t)(i + 11);
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
    }

    for (int i = 0; i < 2; ++i) {
        select_runtime(&contexts[i]);
        if (meo_owners != &list_owners[i] || meo_static_owners != &static_owners[i] ||
            meo_exception_frames != &frames[i] || meo_weak_target(weak[i]) != objects[i] ||
            meo_process_exit_code != (uint32_t)(i + 11))
            return 1;
        fail_next = 1;
        if (meo_allocate_object(&type) || fail_next || meo_weak_target(weak[i]) != objects[i])
            return 2;
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
    }

    select_runtime(&contexts[0]);
    meo_exception_frame_pop(&frames[0]);
    meo_release_owner();
    meo_release_owner();
    meo_release_owner();
    meo_cleanup_statics();
    if (meo_owners || meo_static_owners || live_blocks != 6)
        return 3;

    select_runtime(&contexts[1]);
    if (meo_static_cleanup_done || meo_weak_target(weak[1]) != objects[1] ||
        meo_static_owners != &static_owners[1] || meo_exception_frames != &frames[1])
        return 4;
#ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
#endif
    meo_exception_frame_pop(&frames[1]);
    meo_release_owner();
    meo_release_owner();
    meo_release_owner();
    meo_cleanup_statics();
#ifdef MEO_TEST_STATICS
    {
        MeoRuntimeState class_contexts[2] = {{0}, {0}};
        MeoProgramStatics class_statics[2] = {{0}, {0}};
        for (int i = 0; i < 2; ++i) {
            class_contexts[i].program_statics = &class_statics[i];
            select_runtime(&class_contexts[i]);
            if (meo_m_5265676973747279_method_726561645f636f756e74() != 0 ||
                meo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
                meo_m_5265676973747279_method_726561645f636f756e74() != 1)
                return 5;
#ifdef MEO_RUNTIME_VALIDATE
            meo_validate_runtime(1);
#endif
        }
        select_runtime(&class_contexts[0]);
        if (meo_m_5265676973747279_method_726561645f726f6f74() != 41 ||
            meo_m_5265676973747279_method_726561645f636f756e74() != 2)
            return 6;
        meo_cleanup_statics();
        select_runtime(&class_contexts[1]);
        if (meo_m_5265676973747279_method_726561645f636f756e74() != 1 ||
            meo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 7;
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
        meo_cleanup_statics();
    }
#endif
#ifdef MEO_TEST_FATAL
    {
        static MeoRuntimeState fatal_contexts[2];
        static MeoProgramStatics fatal_statics[2];
        static MeoExceptionFrame frame;
        static jmp_buf boundary;
        for (int i = 0; i < 2; ++i) {
            fatal_contexts[i].program_statics = &fatal_statics[i];
            select_runtime(&fatal_contexts[i]);
            if (meo_m_5265676973747279_method_726561645f726f6f74() != 41)
                return 8;
        }
        select_runtime(&fatal_contexts[0]);
        meo_pending_exception = malloc(sizeof(*meo_pending_exception));
        if (!meo_pending_exception)
            return 9;
        *meo_pending_exception = (MeoExceptionRecord){0};
        meo_pending_exception->payload = malloc(8);
        if (!meo_pending_exception->payload)
            return 10;
        fatal_contexts[0].fatal_boundary = &boundary;
        if (setjmp(boundary) == 0) {
            /* Match an export adapter. Fatal unwind visits the live frame
               before reaching the library boundary. */
            meo_exception_frame_push(&frame, meo_owners);
            if (setjmp(frame.target)) {
                meo_exception_frame_pop(&frame);
                if (meo_pending_exception || !fatal_contexts[0].fatal_unwinding)
                    return 14;
                meo_exception_forward();
            }
            fail_next = 1;
            meo_f_7365745f74656d706f726172795f7761746368_0();
            return 11;
        }
        fatal_contexts[0].fatal_boundary = NULL;
        if (!fatal_contexts[0].fatal_failed || fatal_contexts[0].fatal_cleanup_active ||
            meo_owners || meo_static_owners || meo_exception_frames || meo_pending_exception ||
            meo_catch_context || live_blocks != 1)
            return 12;
        select_runtime(&fatal_contexts[1]);
        if (meo_m_5265676973747279_method_726561645f636f756e74() != 1 ||
            meo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 13;
#ifdef MEO_RUNTIME_VALIDATE
        meo_validate_runtime(1);
#endif
        meo_cleanup_statics();
    }
#endif
#ifdef MEO_TEST_LIFECYCLE
    {
        static MeoLibraryContext sentinel;
        static MeoLibraryContext *first, *second;
        static jmp_buf boundary;
        select_runtime(&meo_default_runtime);
        first = &sentinel;
        fail_next = 1;
        if (meo_library_context_create(&first) != MEO_LIBRARY_FAILED || first != &sentinel ||
            meo_library_context_create(NULL) != MEO_LIBRARY_INVALID_ARGUMENT ||
            meo_library_context_enter(&sentinel) != MEO_LIBRARY_INVALID_ARGUMENT ||
            meo_library_context_destroy(&sentinel) != MEO_LIBRARY_INVALID_ARGUMENT)
            return 15;
#ifndef _WIN32
        fail_mutex_init = 1;
        if (meo_library_context_create(&first) != MEO_LIBRARY_PLATFORM_ERROR ||
            first != &sentinel || fail_mutex_init || live_blocks)
            return 24;
#endif
        if (meo_library_context_create(&first) != MEO_LIBRARY_OK ||
            meo_library_context_create(&second) != MEO_LIBRARY_OK)
            return 16;
        if (meo_library_lock(first) != MEO_LIBRARY_OK ||
            meo_library_context_enter(first) != MEO_LIBRARY_BUSY)
            return 17;
        meo_library_unlock(first);
        if (meo_library_context_enter(first) != MEO_LIBRARY_OK ||
            meo_library_context_enter(second) != MEO_LIBRARY_REENTRANT ||
            meo_library_context_destroy(first) != MEO_LIBRARY_REENTRANT ||
            meo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 18;
        meo_library_context_leave(first);
        if (meo_library_context_enter(second) != MEO_LIBRARY_OK ||
            meo_m_5265676973747279_method_726561645f636f756e74() != 0 ||
            meo_m_5265676973747279_method_726561645f726f6f74() != 41)
            return 19;
        meo_library_context_leave(second);
        if (meo_library_context_enter(first) != MEO_LIBRARY_OK ||
            meo_m_5265676973747279_method_726561645f636f756e74() != 1)
            return 20;
        first->runtime.fatal_boundary = &boundary;
        if (setjmp(boundary) == 0) {
            fail_next = 1;
            meo_f_7365745f74656d706f726172795f7761746368_0();
            return 21;
        }
        first->runtime.fatal_boundary = NULL;
        meo_library_context_leave(first);
        if (meo_library_context_enter(first) != MEO_LIBRARY_FAILED ||
            meo_library_context_destroy(first) != MEO_LIBRARY_OK ||
            meo_library_context_enter(second) != MEO_LIBRARY_OK ||
            meo_m_5265676973747279_method_726561645f636f756e74() != 1)
            return 22;
        meo_library_context_leave(second);
        if (meo_library_context_destroy(second) != MEO_LIBRARY_OK ||
            meo_library_context_destroy(NULL) != MEO_LIBRARY_INVALID_ARGUMENT)
            return 23;
#ifndef _WIN32
        pid_t child = fork();
        if (child < 0)
            return 25;
        if (!child) {
            struct rlimit no_core = {0, 0};
            MeoLibraryContext *context = NULL;
            jmp_buf cleanup_boundary;
            if (setrlimit(RLIMIT_CORE, &no_core) ||
                meo_library_context_create(&context) != MEO_LIBRARY_OK ||
                meo_library_context_enter(context) != MEO_LIBRARY_OK)
                _exit(26);
            context->runtime.fatal_boundary = &cleanup_boundary;
            context->runtime.fatal_cleanup_active = 1;
            meo_cleanup_and_exit();
            _exit(27);
        }
        int status;
        if (waitpid(child, &status, 0) != child || !WIFEXITED(status) || WEXITSTATUS(status) != 125)
            return 28;
#endif
    }
#endif
    select_runtime(&meo_default_runtime);
    return live_blocks != 0;
}
