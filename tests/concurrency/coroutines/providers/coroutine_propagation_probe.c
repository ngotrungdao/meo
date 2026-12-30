#ifndef MEO_PROPAGATION_EMBEDDED
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[256];
static size_t live_count;
static unsigned attempts, fail_at;

static void track(void *pointer) {
    if (!pointer)
        return;
    if (live_count == sizeof(live) / sizeof(live[0]))
        abort();
    live[live_count++] = pointer;
}

static size_t tracked_index(void *pointer) {
    for (size_t i = 0; i < live_count; ++i)
        if (live[i] == pointer)
            return i;
    fputs("allocation ledger: unknown pointer\n", stderr);
    abort();
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = malloc(size);
    track(result);
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    track(result);
    return result;
}

static void *probe_realloc(void *old, size_t size) {
    if (old && !size)
        abort();
    int was_null = old == NULL;
    size_t index = was_null ? 0 : tracked_index(old);
    if (++attempts == fail_at)
        return NULL;
    void *result = realloc(old, size);
    if (result) {
        if (was_null)
            track(result);
        else
            live[index] = result;
    }
    return result;
}

static void probe_free(void *pointer) {
    if (pointer) {
        size_t index = tracked_index(pointer);
        live[index] = live[--live_count];
        free(pointer);
    }
}

static void check_ledger(void) {
    if (live_count) {
        fprintf(stderr, "allocation ledger: %zu live blocks\n", live_count);
        fflush(stderr);
        _Exit(98);
    }
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define main meo_generated_program_main
#include "program.c"
#undef main
#endif

typedef enum PropStatus { PROP_OK, PROP_EXCEPTION, PROP_FATAL } PropStatus;

typedef struct PropContext {
    MeoExceptionRecord *pending;
} PropContext;

static unsigned destroyed;

static void release_note(MeoObject *object) {
    (void)object;
    ++destroyed;
}

static const MeoTypeInfo note_type = {.size = sizeof(MeoObject), .release_fields = release_note};

static void require(int condition, const char *message) {
    if (!condition) {
        fprintf(stderr, "propagation probe: %s\n", message);
        abort();
    }
}

static void check_and_cleanup(MeoOwner *boundary) {
#ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
#endif
    meo_cleanup_to(boundary);
}

static PropStatus raise_failure(PropContext *context, int64_t code) {
    require(context->pending == NULL, "exception already pending");
    context->pending = calloc(1, sizeof(*context->pending));
    if (!context->pending) {
#ifdef MEO_PROBE_COORDINATED_FATAL
        return PROP_FATAL;
#else
        fputs("probe exception allocation failed\n", stderr);
        meo_cleanup_and_exit();
#endif
    }
    context->pending->name = "Failure";
    context->pending->payload = malloc(sizeof(code));
    if (!context->pending->payload) {
#ifdef MEO_PROBE_COORDINATED_FATAL
        return PROP_FATAL;
#else
        fputs("probe exception allocation failed\n", stderr);
        meo_cleanup_and_exit();
#endif
    }
    memcpy(context->pending->payload, &code, sizeof(code));
    return PROP_EXCEPTION;
}

static int64_t caught_code(PropContext *context) {
    require(context->pending && context->pending->payload, "missing exception");
    return *(int64_t *)context->pending->payload;
}

static PropStatus relay(PropContext *context) {
    PropStatus status = raise_failure(context, 12);
    if (status == PROP_EXCEPTION) {
        require(caught_code(context) == 12, "inner catch lost exception");
        return status;
    }
    return PROP_OK;
}

static PropStatus nested_finally_throw(PropContext *context) {
    PropStatus status = raise_failure(context, 1);
    MeoExceptionRecord *saved = context->pending;
    MeoOwner saved_owner;
    context->pending = NULL;
    meo_exception_track(&saved_owner, &saved);
    PropStatus secondary = raise_failure(context, 2);
    if (secondary == PROP_EXCEPTION) {
        fprintf(stderr, "MEO secondary exception in finally: %s\n", context->pending->name);
        meo_exception_record_drop(&context->pending);
    }
    context->pending = saved;
    saved = NULL;
    meo_exception_untrack(&saved_owner);
    return status;
}

static PropStatus cleanup_throw(PropContext *context, MeoWeakControl **observed) {
    MeoOwner *boundary = meo_owners;
    MeoOwner object_owner;
    MeoObject *object = meo_new_owner(&object_owner, &note_type);
    *observed = meo_weak_from_owner(object);
    PropStatus status = raise_failure(context, 9);
    meo_cleanup_to(boundary);
    return status;
}

static PropStatus managed_return(PropContext *context, MeoString *result, int throws) {
    MeoOwner *boundary = meo_owners;
    MeoString temporary = {0};
    MeoOwner temporary_owner;
    meo_track_text(&temporary_owner, &temporary);
    meo_string_append(&temporary, meo_string_literal("returned"));
    if (throws) {
        PropStatus status = raise_failure(context, 23);
        meo_cleanup_to(boundary);
        return status;
    }
    puts("return finally");
    *result = meo_string_take(&temporary);
    meo_cleanup_to(boundary);
    return PROP_OK;
}

static PropStatus owned_return(PropContext *context, MeoOwner *result, MeoWeakControl **observed, int throws) {
    MeoOwner *boundary = meo_owners;
    MeoOwner temporary_owner;
    MeoObject *object = meo_new_owner(&temporary_owner, &note_type);
    *observed = meo_weak_from_owner(object);
    if (throws) {
        PropStatus status = raise_failure(context, 31);
        meo_cleanup_to(boundary);
        return status;
    }
    meo_disarm_owner(&temporary_owner);
    meo_track_owner(result, object);
    return PROP_OK;
}

#ifndef MEO_PROPAGATION_EMBEDDED
int main(int argc, char **argv) {
    if (argc < 2 || argc > 3)
        return 2;
    if (argc == 3)
        fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    if (atexit(check_ledger) != 0)
        return 2;
    MeoOwner *boundary = meo_owners;
    MeoOwner pending_owner;
    PropContext context = {0};
    meo_exception_track(&pending_owner, &context.pending);
    PropStatus status;

    if (strcmp(argv[1], "rethrow") == 0) {
        status = relay(&context);
        require(status == PROP_EXCEPTION && caught_code(&context) == 12, "rethrow failed");
        printf("%lld\n", (long long)caught_code(&context));
        meo_exception_record_drop(&context.pending);
    } else if (strcmp(argv[1], "finally-throw") == 0) {
        status = nested_finally_throw(&context);
        require(status == PROP_EXCEPTION && caught_code(&context) == 1, "primary exception lost");
        printf("%lld\n", (long long)caught_code(&context));
        meo_exception_record_drop(&context.pending);
    } else if (strcmp(argv[1], "cleanup") == 0) {
        MeoWeakControl *observed = NULL;
        MeoOwner weak_owner;
        meo_track_weak(&weak_owner, &observed);
        status = cleanup_throw(&context, &observed);
        require(status == PROP_EXCEPTION && caught_code(&context) == 9, "cleanup exception lost");
        printf("%lld\n", (long long)caught_code(&context));
        meo_exception_record_drop(&context.pending);
        require(!meo_weak_target(observed) && destroyed == 1, "weak expiration or cleanup failed");
        puts("true");
        check_and_cleanup(&pending_owner);
    } else if (strcmp(argv[1], "managed") == 0 || strcmp(argv[1], "managed-throw") == 0) {
        int throws = strcmp(argv[1], "managed-throw") == 0;
        MeoString result = {0};
        MeoOwner result_owner;
        meo_track_text(&result_owner, &result);
        status = managed_return(&context, &result, throws);
        if (throws) {
            require(status == PROP_EXCEPTION && caught_code(&context) == 23 && !result.bytes,
                    "managed return was not rolled back");
            meo_exception_record_drop(&context.pending);
        } else {
            require(status == PROP_OK && result.length == 8, "managed return failed");
            printf("%.*s\n", (int)result.length, result.bytes);
        }
#ifdef MEO_PROBE_BREAK_CLEANUP
        if (!throws)
            exit(0);
#endif
        check_and_cleanup(&pending_owner);
    } else if (strcmp(argv[1], "owned") == 0 || strcmp(argv[1], "owned-throw") == 0) {
        int throws = strcmp(argv[1], "owned-throw") == 0;
        MeoWeakControl *observed = NULL;
        MeoOwner weak_owner, result_owner;
        meo_track_weak(&weak_owner, &observed);
        status = owned_return(&context, &result_owner, &observed, throws);
        if (throws) {
            require(status == PROP_EXCEPTION && caught_code(&context) == 31 &&
                    !meo_weak_target(observed) && destroyed == 1, "owned return was not rolled back");
            meo_exception_record_drop(&context.pending);
        } else {
            require(status == PROP_OK && meo_weak_target(observed) && destroyed == 0, "owned return failed");
            meo_release_owner();
            require(!meo_weak_target(observed) && destroyed == 1, "owned return cleanup failed");
        }
        check_and_cleanup(&pending_owner);
    } else {
        return 2;
    }
#ifdef MEO_RUNTIME_VALIDATE
    meo_validate_runtime(1);
#endif
    meo_cleanup_to(boundary);
    require(!context.pending && !meo_exception_frames && !meo_catch_context, "exception state remains live");
    return 0;
}
#endif
