#ifdef VO4_LIBRARY_RUNTIME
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
    VO4_LIBRARY_OK, VO4_LIBRARY_INVALID_ARGUMENT, VO4_LIBRARY_BUSY,
    VO4_LIBRARY_REENTRANT, VO4_LIBRARY_FAILED, VO4_LIBRARY_PLATFORM_ERROR,
    VO4_LIBRARY_EXCEPTION, VO4_LIBRARY_FATAL, VO4_LIBRARY_BUFFER_TOO_SMALL
};
static char vo_library_identity;
typedef struct { void *target; size_t bytes; void *staged; } VoCopyRange;
typedef struct { VoCopyRange *ranges; size_t count, capacity; } VoCopyPlan;
static int vo_copy_range(VoCopyPlan *plan, void *target, size_t bytes) {
    if (!bytes) return VO4_LIBRARY_OK;
    if (!target || bytes > UINTPTR_MAX - (uintptr_t)target) return VO4_LIBRARY_INVALID_ARGUMENT;
    if (plan->count == plan->capacity) {
        if (plan->capacity > SIZE_MAX / sizeof(VoCopyRange) / 2) return VO4_LIBRARY_FAILED;
        size_t capacity = plan->capacity ? plan->capacity * 2 : 8;
        VoCopyRange *ranges = malloc(capacity * sizeof(*ranges));
        if (!ranges) return VO4_LIBRARY_FAILED;
        if (plan->count) memcpy(ranges, plan->ranges, plan->count * sizeof(*ranges));
        free(plan->ranges);
        plan->ranges = ranges;
        plan->capacity = capacity;
    }
    plan->ranges[plan->count++] = (VoCopyRange){target, bytes, NULL};
    return VO4_LIBRARY_OK;
}
static int vo_copy_order(const void *left, const void *right) {
    uintptr_t a = (uintptr_t)((const VoCopyRange *)left)->target;
    uintptr_t b = (uintptr_t)((const VoCopyRange *)right)->target;
    return (a > b) - (a < b);
}
static int vo_copy_validate(VoCopyPlan *plan) {
    if (plan->count > 1) qsort(plan->ranges, plan->count, sizeof(VoCopyRange), vo_copy_order);
    for (size_t i = 1; i < plan->count; ++i) {
        VoCopyRange *prev = &plan->ranges[i - 1];
        if ((uintptr_t)plan->ranges[i].target - (uintptr_t)prev->target < prev->bytes)
            return VO4_LIBRARY_INVALID_ARGUMENT;
    }
    return VO4_LIBRARY_OK;
}
static void *vo_copy_stage(VoCopyPlan *plan, void *target, size_t bytes) {
    VoCopyRange key = {target, bytes, NULL};
    VoCopyRange *range = bsearch(&key, plan->ranges, plan->count, sizeof(key), vo_copy_order);
    if (!range || range->bytes != bytes || range->staged) return NULL;
    range->staged = malloc(bytes);
    if (range->staged) memcpy(range->staged, target, bytes);
    return range->staged;
}
static void vo_copy_finish(VoCopyPlan *plan, int publish) {
    for (size_t i = 0; i < plan->count; ++i) {
        VoCopyRange *range = &plan->ranges[i];
        if (publish && range->staged) memcpy(range->target, range->staged, range->bytes);
        free(range->staged);
    }
    free(plan->ranges);
}
/* Tokens are never reused during this image's lifetime, even across contexts. */
static uint64_t vo_library_array_token;
#ifdef _WIN32
static SRWLOCK vo_library_array_token_lock = SRWLOCK_INIT;
#else
static pthread_mutex_t vo_library_array_token_lock = PTHREAD_MUTEX_INITIALIZER;
#endif
static int vo_library_array_next_token(uint64_t *result) {
#ifdef _WIN32
    AcquireSRWLockExclusive(&vo_library_array_token_lock);
#else
    if (pthread_mutex_lock(&vo_library_array_token_lock)) return VO4_LIBRARY_PLATFORM_ERROR;
#endif
    int status = VO4_LIBRARY_FAILED;
    if (vo_library_array_token != UINT64_MAX) {
        *result = ++vo_library_array_token;
        status = VO4_LIBRARY_OK;
    }
#ifdef _WIN32
    ReleaseSRWLockExclusive(&vo_library_array_token_lock);
#else
    if (pthread_mutex_unlock(&vo_library_array_token_lock)) abort();
#endif
    return status;
}
typedef struct { unsigned char *data; size_t length; } VoLibraryBuffer;
typedef struct VoLibraryArray {
    void *data;
    size_t length, element_size;
    int element_type;
    uint64_t token;
    struct VoLibraryArray *next;
} VoLibraryArray;
typedef struct { const char *name, *path; int32_t line; } VoLibraryError;
typedef struct VoLibraryContext {
    const void *identity;
    VoRuntimeState runtime;
    VoProgramStatics statics;
    VoLibraryError error;
    VoLibraryArray *arrays;
#ifdef _WIN32
    volatile LONG in_use;
#else
    pthread_mutex_t mutex;
#endif
} VoLibraryContext;
static int vo_library_lock(VoLibraryContext *context) {
#ifdef _WIN32
    return InterlockedCompareExchange(&context->in_use, 1, 0) ?
           VO4_LIBRARY_BUSY : VO4_LIBRARY_OK;
#else
    int error = pthread_mutex_trylock(&context->mutex);
    return !error ? VO4_LIBRARY_OK : error == EBUSY ?
           VO4_LIBRARY_BUSY : VO4_LIBRARY_PLATFORM_ERROR;
#endif
}
static void vo_library_unlock(VoLibraryContext *context) {
#ifdef _WIN32
    if (InterlockedExchange(&context->in_use, 0) != 1) abort();
#else
    if (pthread_mutex_unlock(&context->mutex)) abort();
#endif
}
static int vo_library_context_create(VoLibraryContext **result) {
    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;
    if (!vo_runtime_context_reserve()) return VO4_LIBRARY_PLATFORM_ERROR;
    if (vo_active_runtime != &vo_default_runtime) {
        vo_runtime_context_release();
        return VO4_LIBRARY_REENTRANT;
    }
    VoLibraryContext *context = calloc(1, sizeof(*context));
    if (!context || !vo_configure_traces(&context->runtime)) {
        free(context);
        vo_runtime_context_release();
        return VO4_LIBRARY_FAILED;
    }
#ifndef _WIN32
    if (pthread_mutex_init(&context->mutex, NULL)) {
        free(context);
        vo_runtime_context_release();
        return VO4_LIBRARY_PLATFORM_ERROR;
    }
#endif
    context->identity = &vo_library_identity;
    context->runtime.program_statics = &context->statics;
    *result = context;
    return VO4_LIBRARY_OK;
}
static int vo_library_context_enter(VoLibraryContext *context) {
    if (!context || context->identity != &vo_library_identity) return VO4_LIBRARY_INVALID_ARGUMENT;
    if (!vo_runtime_thread_ready()) return VO4_LIBRARY_PLATFORM_ERROR;
    if (vo_active_runtime != &vo_default_runtime) return VO4_LIBRARY_REENTRANT;
    int status = vo_library_lock(context);
    if (status != VO4_LIBRARY_OK) return status;
    if (context->runtime.fatal_failed) {
        vo_library_unlock(context);
        return VO4_LIBRARY_FAILED;
    }
    if (!vo_runtime_activate(&context->runtime)) {
        vo_library_unlock(context);
        return VO4_LIBRARY_PLATFORM_ERROR;
    }
    return VO4_LIBRARY_OK;
}
static void vo_library_context_leave(VoLibraryContext *context) {
    if (vo_active_runtime != &context->runtime) abort();
    if (!vo_runtime_activate(&vo_default_runtime)) {
        fputs("VO4 runtime thread deactivation failed\n", stderr);
        abort();
    }
    vo_library_unlock(context);
}
static int vo_library_last_error(VoLibraryContext *context, VoLibraryError *result) {
    if (!result) return VO4_LIBRARY_INVALID_ARGUMENT;
    int status = vo_library_context_enter(context);
    if (status != VO4_LIBRARY_OK) return status;
    *result = context->error;
    vo_library_context_leave(context);
    return VO4_LIBRARY_OK;
}
static int vo_library_last_error_message(VoLibraryContext *context, char *buffer,
                                         size_t capacity, size_t *required) {
    if (!required || (!buffer && capacity)) return VO4_LIBRARY_INVALID_ARGUMENT;
    int status = vo_library_context_enter(context);
    if (status != VO4_LIBRARY_OK) return status;
    int length = context->error.name ?
        snprintf(NULL, 0, "%s at %s:%d", context->error.name, context->error.path,
                 (int)context->error.line) : 0;
    if (length < 0) status = VO4_LIBRARY_PLATFORM_ERROR;
    else {
        *required = (size_t)length + 1;
        if (capacity < *required) status = VO4_LIBRARY_BUFFER_TOO_SMALL;
        else if (!context->error.name) buffer[0] = 0;
        else if (snprintf(buffer, capacity, "%s at %s:%d", context->error.name,
                          context->error.path, (int)context->error.line) != length)
            status = VO4_LIBRARY_PLATFORM_ERROR;
    }
    vo_library_context_leave(context);
    return status;
}
static int vo_library_buffer_release(VoLibraryBuffer *buffer) {
    if (!buffer) return VO4_LIBRARY_INVALID_ARGUMENT;
    free(buffer->data);
    *buffer = (VoLibraryBuffer){0};
    return VO4_LIBRARY_OK;
}
static int vo_library_buffer_copy(VoLibraryBuffer *result, const void *data, size_t length) {
    unsigned char *copy = length ? malloc(length) : NULL;
    if (length && !copy) return VO4_LIBRARY_FAILED;
    if (length) memcpy(copy, data, length);
    *result = (VoLibraryBuffer){copy, length};
    return VO4_LIBRARY_OK;
}
static int vo_library_context_destroy(VoLibraryContext *context) {
    if (!context || context->identity != &vo_library_identity) return VO4_LIBRARY_INVALID_ARGUMENT;
    if (!vo_runtime_thread_ready()) return VO4_LIBRARY_PLATFORM_ERROR;
    if (vo_active_runtime != &vo_default_runtime) return VO4_LIBRARY_REENTRANT;
    int status = vo_library_lock(context);
    if (status != VO4_LIBRARY_OK) return status;
    if (context->arrays) {
        vo_library_unlock(context);
        return VO4_LIBRARY_BUSY;
    }
    if (!vo_runtime_activate(&context->runtime)) {
        vo_library_unlock(context);
        return VO4_LIBRARY_PLATFORM_ERROR;
    }
    if (vo_owners || vo_exception_frames || vo_pending_exception || vo_catch_context ||
        vo_pending_expirations || context->runtime.fatal_boundary) abort();
    jmp_buf cleanup_boundary;
    context->runtime.fatal_boundary = &cleanup_boundary;
    context->runtime.fatal_cleanup_active = 1;
    vo_cleanup_statics();
    context->runtime.fatal_cleanup_active = 0;
    context->runtime.fatal_boundary = NULL;
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_debug_live_allocations || vo_debug_live_weak_controls || vo_debug_live_weak_entries) abort();
#endif
    context->runtime.fatal_failed = 1;
    vo_library_context_leave(context);
#ifndef _WIN32
    if (pthread_mutex_destroy(&context->mutex)) return VO4_LIBRARY_PLATFORM_ERROR;
#endif
    vo_runtime_context_release();
    context->identity = NULL;
    free(context);
    return VO4_LIBRARY_OK;
}
#endif

