#ifdef MEO_LIBRARY_RUNTIME
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <errno.h>
#include <pthread.h>
#endif
enum {
    MEO_LIBRARY_OK, MEO_LIBRARY_INVALID_ARGUMENT, MEO_LIBRARY_BUSY,
    MEO_LIBRARY_REENTRANT, MEO_LIBRARY_FAILED, MEO_LIBRARY_PLATFORM_ERROR,
    MEO_LIBRARY_EXCEPTION, MEO_LIBRARY_FATAL, MEO_LIBRARY_BUFFER_TOO_SMALL
};
static char meo_library_identity;
typedef struct { void *target; size_t bytes; void *staged; } MeoCopyRange;
typedef struct { MeoCopyRange *ranges; size_t count, capacity; } MeoCopyPlan;
static int meo_copy_range(MeoCopyPlan *plan, void *target, size_t bytes) {
    if (!bytes) return MEO_LIBRARY_OK;
    if (!target || bytes > UINTPTR_MAX - (uintptr_t)target) return MEO_LIBRARY_INVALID_ARGUMENT;
    if (plan->count == plan->capacity) {
        if (plan->capacity > SIZE_MAX / sizeof(MeoCopyRange) / 2) return MEO_LIBRARY_FAILED;
        size_t capacity = plan->capacity ? plan->capacity * 2 : 8;
        MeoCopyRange *ranges = malloc(capacity * sizeof(*ranges));
        if (!ranges) return MEO_LIBRARY_FAILED;
        if (plan->count) memcpy(ranges, plan->ranges, plan->count * sizeof(*ranges));
        free(plan->ranges);
        plan->ranges = ranges;
        plan->capacity = capacity;
    }
    plan->ranges[plan->count++] = (MeoCopyRange){target, bytes, NULL};
    return MEO_LIBRARY_OK;
}
static int meo_copy_order(const void *left, const void *right) {
    uintptr_t a = (uintptr_t)((const MeoCopyRange *)left)->target;
    uintptr_t b = (uintptr_t)((const MeoCopyRange *)right)->target;
    return (a > b) - (a < b);
}
static int meo_copy_validate(MeoCopyPlan *plan) {
    if (plan->count > 1) qsort(plan->ranges, plan->count, sizeof(MeoCopyRange), meo_copy_order);
    for (size_t i = 1; i < plan->count; ++i) {
        MeoCopyRange *prev = &plan->ranges[i - 1];
        if ((uintptr_t)plan->ranges[i].target - (uintptr_t)prev->target < prev->bytes)
            return MEO_LIBRARY_INVALID_ARGUMENT;
    }
    return MEO_LIBRARY_OK;
}
static void *meo_copy_stage(MeoCopyPlan *plan, void *target, size_t bytes) {
    MeoCopyRange key = {target, bytes, NULL};
    MeoCopyRange *range = bsearch(&key, plan->ranges, plan->count, sizeof(key), meo_copy_order);
    if (!range || range->bytes != bytes || range->staged) return NULL;
    range->staged = malloc(bytes);
    if (range->staged) memcpy(range->staged, target, bytes);
    return range->staged;
}
static void meo_copy_finish(MeoCopyPlan *plan, int publish) {
    for (size_t i = 0; i < plan->count; ++i) {
        MeoCopyRange *range = &plan->ranges[i];
        if (publish && range->staged) memcpy(range->target, range->staged, range->bytes);
        free(range->staged);
    }
    free(plan->ranges);
}
/* Tokens are never reused during this image's lifetime, even across contexts. */
static uint64_t meo_library_array_token;
#ifdef _WIN32
static SRWLOCK meo_library_array_token_lock = SRWLOCK_INIT;
#else
static pthread_mutex_t meo_library_array_token_lock = PTHREAD_MUTEX_INITIALIZER;
#endif
static int meo_library_array_next_token(uint64_t *result) {
#ifdef _WIN32
    AcquireSRWLockExclusive(&meo_library_array_token_lock);
#else
    if (pthread_mutex_lock(&meo_library_array_token_lock)) return MEO_LIBRARY_PLATFORM_ERROR;
#endif
    int status = MEO_LIBRARY_FAILED;
    if (meo_library_array_token != UINT64_MAX) {
        *result = ++meo_library_array_token;
        status = MEO_LIBRARY_OK;
    }
#ifdef _WIN32
    ReleaseSRWLockExclusive(&meo_library_array_token_lock);
#else
    if (pthread_mutex_unlock(&meo_library_array_token_lock)) abort();
#endif
    return status;
}
typedef struct { unsigned char *data; size_t length; } MeoLibraryBuffer;
typedef struct MeoLibraryArray {
    void *data;
    size_t length, element_size;
    int element_type;
    uint64_t token;
    struct MeoLibraryArray *next;
} MeoLibraryArray;
typedef struct { const char *name, *path; int32_t line; } MeoLibraryError;
typedef struct MeoLibraryContext {
    const void *identity;
    MeoRuntimeState runtime;
    MeoProgramStatics statics;
    MeoLibraryError error;
    MeoLibraryArray *arrays;
#ifdef _WIN32
    volatile LONG in_use;
#else
    pthread_mutex_t mutex;
#endif
} MeoLibraryContext;
static int meo_library_lock(MeoLibraryContext *context) {
#ifdef _WIN32
    return InterlockedCompareExchange(&context->in_use, 1, 0) ?
           MEO_LIBRARY_BUSY : MEO_LIBRARY_OK;
#else
    int error = pthread_mutex_trylock(&context->mutex);
    return !error ? MEO_LIBRARY_OK : error == EBUSY ?
           MEO_LIBRARY_BUSY : MEO_LIBRARY_PLATFORM_ERROR;
#endif
}
static void meo_library_unlock(MeoLibraryContext *context) {
#ifdef _WIN32
    if (InterlockedExchange(&context->in_use, 0) != 1) abort();
#else
    if (pthread_mutex_unlock(&context->mutex)) abort();
#endif
}
static int meo_library_context_create(MeoLibraryContext **result) {
    if (!result) return MEO_LIBRARY_INVALID_ARGUMENT;
    if (!meo_runtime_context_reserve()) return MEO_LIBRARY_PLATFORM_ERROR;
    if (meo_active_runtime != &meo_default_runtime) {
        meo_runtime_context_release();
        return MEO_LIBRARY_REENTRANT;
    }
    MeoLibraryContext *context = calloc(1, sizeof(*context));
    if (!context || !meo_configure_traces(&context->runtime)) {
        free(context);
        meo_runtime_context_release();
        return MEO_LIBRARY_FAILED;
    }
#ifndef _WIN32
    if (pthread_mutex_init(&context->mutex, NULL)) {
        free(context);
        meo_runtime_context_release();
        return MEO_LIBRARY_PLATFORM_ERROR;
    }
#endif
    context->identity = &meo_library_identity;
    context->runtime.program_statics = &context->statics;
    *result = context;
    return MEO_LIBRARY_OK;
}
static int meo_library_context_enter(MeoLibraryContext *context) {
    if (!context || context->identity != &meo_library_identity) return MEO_LIBRARY_INVALID_ARGUMENT;
    if (!meo_runtime_thread_ready()) return MEO_LIBRARY_PLATFORM_ERROR;
    if (meo_active_runtime != &meo_default_runtime) return MEO_LIBRARY_REENTRANT;
    int status = meo_library_lock(context);
    if (status != MEO_LIBRARY_OK) return status;
    if (context->runtime.fatal_failed) {
        meo_library_unlock(context);
        return MEO_LIBRARY_FAILED;
    }
    if (!meo_runtime_activate(&context->runtime)) {
        meo_library_unlock(context);
        return MEO_LIBRARY_PLATFORM_ERROR;
    }
    return MEO_LIBRARY_OK;
}
static void meo_library_context_leave(MeoLibraryContext *context) {
    if (meo_active_runtime != &context->runtime) abort();
    if (!meo_runtime_activate(&meo_default_runtime)) {
        fputs("MEO runtime thread deactivation failed\n", stderr);
        abort();
    }
    meo_library_unlock(context);
}
static int meo_library_last_error(MeoLibraryContext *context, MeoLibraryError *result) {
    if (!result) return MEO_LIBRARY_INVALID_ARGUMENT;
    int status = meo_library_context_enter(context);
    if (status != MEO_LIBRARY_OK) return status;
    *result = context->error;
    meo_library_context_leave(context);
    return MEO_LIBRARY_OK;
}
static int meo_library_last_error_message(MeoLibraryContext *context, char *buffer,
                                         size_t capacity, size_t *required) {
    if (!required || (!buffer && capacity)) return MEO_LIBRARY_INVALID_ARGUMENT;
    int status = meo_library_context_enter(context);
    if (status != MEO_LIBRARY_OK) return status;
    int length = context->error.name ?
        snprintf(NULL, 0, "%s at %s:%d", context->error.name, context->error.path,
                 (int)context->error.line) : 0;
    if (length < 0) status = MEO_LIBRARY_PLATFORM_ERROR;
    else {
        *required = (size_t)length + 1;
        if (capacity < *required) status = MEO_LIBRARY_BUFFER_TOO_SMALL;
        else if (!context->error.name) buffer[0] = 0;
        else if (snprintf(buffer, capacity, "%s at %s:%d", context->error.name,
                          context->error.path, (int)context->error.line) != length)
            status = MEO_LIBRARY_PLATFORM_ERROR;
    }
    meo_library_context_leave(context);
    return status;
}
static int meo_library_buffer_release(MeoLibraryBuffer *buffer) {
    if (!buffer) return MEO_LIBRARY_INVALID_ARGUMENT;
    free(buffer->data);
    *buffer = (MeoLibraryBuffer){0};
    return MEO_LIBRARY_OK;
}
static int meo_library_buffer_copy(MeoLibraryBuffer *result, const void *data, size_t length) {
    unsigned char *copy = length ? malloc(length) : NULL;
    if (length && !copy) return MEO_LIBRARY_FAILED;
    if (length) memcpy(copy, data, length);
    *result = (MeoLibraryBuffer){copy, length};
    return MEO_LIBRARY_OK;
}
static int meo_library_context_destroy(MeoLibraryContext *context) {
    if (!context || context->identity != &meo_library_identity) return MEO_LIBRARY_INVALID_ARGUMENT;
    if (!meo_runtime_thread_ready()) return MEO_LIBRARY_PLATFORM_ERROR;
    if (meo_active_runtime != &meo_default_runtime) return MEO_LIBRARY_REENTRANT;
    int status = meo_library_lock(context);
    if (status != MEO_LIBRARY_OK) return status;
    if (context->arrays) {
        meo_library_unlock(context);
        return MEO_LIBRARY_BUSY;
    }
    if (!meo_runtime_activate(&context->runtime)) {
        meo_library_unlock(context);
        return MEO_LIBRARY_PLATFORM_ERROR;
    }
    if (meo_owners || meo_exception_frames || meo_pending_exception || meo_catch_context ||
        meo_pending_expirations || context->runtime.fatal_boundary) abort();
    jmp_buf cleanup_boundary;
    context->runtime.fatal_boundary = &cleanup_boundary;
    context->runtime.fatal_cleanup_active = 1;
    meo_cleanup_statics();
    context->runtime.fatal_cleanup_active = 0;
    context->runtime.fatal_boundary = NULL;
#ifdef MEO_RUNTIME_VALIDATE
    if (meo_debug_live_allocations || meo_debug_live_weak_controls || meo_debug_live_weak_entries) abort();
#endif
    context->runtime.fatal_failed = 1;
    meo_library_context_leave(context);
#ifndef _WIN32
    if (pthread_mutex_destroy(&context->mutex)) return MEO_LIBRARY_PLATFORM_ERROR;
#endif
    meo_runtime_context_release();
    context->identity = NULL;
    free(context);
    return MEO_LIBRARY_OK;
}
#endif
