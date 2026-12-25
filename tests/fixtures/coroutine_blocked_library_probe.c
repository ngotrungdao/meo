#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#endif

static _Atomic int fail_next_allocation;
static unsigned injected_failures;
struct MeoTypeInfo;
static _Thread_local const struct MeoTypeInfo *allocation_type;
static void probe_note_allocation_type(const struct MeoTypeInfo *type) {
    allocation_type = type;
}
static void *probe_calloc(size_t count, size_t size, const char *caller);

#define calloc(count, size) probe_calloc((count), (size), __func__)
#define main meo_generated_program_main
#include "program.c"
#undef main
#undef calloc

static void *probe_calloc(size_t count, size_t size, const char *caller) {
    if (atomic_exchange_explicit(&fail_next_allocation, 0, memory_order_relaxed)) {
#ifdef MEO_PROBE_WRONG_ALLOCATION_TARGET
        const MeoTypeInfo *expected = &meo_native_resource_type;
#else
        const MeoTypeInfo *expected = &meo_class_426c6f636b656450726f62654f626a656374_type;
#endif
        if (strcmp(caller, "meo_allocate_object") || allocation_type != expected ||
            count != 1 || size != sizeof(MeoAllocation) + expected->size) {
            fputs("allocation injection target mismatch\n", stderr);
            abort();
        }
        ++injected_failures;
        return NULL;
    }
    return calloc(count, size);
}

typedef struct ReclamationRecord {
    MeoRuntimeState *runtime;
    MeoNativeResource *resources[2];
    size_t count;
} ReclamationRecord;

static _Atomic int phase;
static ReclamationRecord *building_record, *published;
static MeoLibraryContext *failed_context;
static int handles[2];
static unsigned releases[2];
static int32_t fatal_status;
static int64_t fatal_output = 123;
static int allocation_mode;

static void pause_briefly(void) {
#ifdef _WIN32
    Sleep(1);
#else
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
#endif
}

void *meo_block_open(int index) {
    if (index < 0 || index >= 2) {
        fputs("invalid library native handle\n", stderr);
        abort();
    }
    return &handles[index];
}

int meo_block_release(void *handle) {
    if (handle == &handles[0]) {
        ++releases[0];
        atomic_store_explicit(&phase, 1, memory_order_release);
        while (atomic_load_explicit(&phase, memory_order_acquire) == 1)
            pause_briefly();
    } else if (handle == &handles[1]) {
        ++releases[1];
    } else {
        fputs("unexpected library native handle\n", stderr);
        abort();
    }
    return 0;
}

void meo_block_before_failure(void) {
    if (!building_record) {
        fputs("missing library cleanup record\n", stderr);
        abort();
    }
    building_record->runtime = meo_active_runtime;
    for (MeoOwner *owner = meo_owners; owner; owner = owner->previous) {
        if (!owner->object || owner->object->type != &meo_native_resource_type)
            continue;
        MeoNativeResource *resource = (MeoNativeResource *)owner->object;
        for (size_t i = 0; i < 2; ++i)
            if (resource->handle == &handles[i])
                building_record->resources[i] = resource;
    }
    if (!building_record->resources[0] || !building_record->resources[1]) {
        fputs("library native resources not found\n", stderr);
        abort();
    }
    building_record->count = 2;
#ifdef MEO_PROBE_OMIT_DETACHED
    building_record->count = 1;
#endif
    published = building_record;
#ifdef MEO_PROBE_RETIRE_EARLY
    published = NULL;
#endif
}

void meo_block_before_allocation(void) {
    meo_block_before_failure();
    atomic_store_explicit(&fail_next_allocation, 1, memory_order_relaxed);
}

int64_t meo_block_mode(void) {
    return allocation_mode;
}

static void run_export(void) {
    ReclamationRecord record = {0};
    building_record = &record;
    if (allocation_mode)
        fatal_status = meo_p0__meo_block_allocation(failed_context, &fatal_output);
    else
        fatal_status = meo_p0__meo_block_fatal(failed_context, &fatal_output);
    published = NULL;
}

#ifdef _WIN32
static DWORD WINAPI export_thread(void *argument) {
    (void)argument;
    run_export();
    return 0;
}
#else
static void *export_thread(void *argument) {
    (void)argument;
    run_export();
    return NULL;
}
#endif

static int has_object(MeoRuntimeState *runtime, MeoObject *object) {
    for (MeoAllocation *node = runtime->debug_allocations; node; node = node->links.debug_next)
        if ((MeoObject *)(node + 1) == object)
            return 1;
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--allocation") == 0)
        allocation_mode = 1;
    else if (argc != 1) {
        fputs("usage: blocked-library-probe [--allocation]\n", stderr);
        return 2;
    }
    MeoLibraryContext *other = NULL;
    if (meo_p0__context_create(&failed_context) != MEO_LIBRARY_OK) {
        fputs("could not create failed context\n", stderr);
        return 1;
    }
    if (meo_p0__context_create(&other) != MEO_LIBRARY_OK) {
        fputs("could not create independent context\n", stderr);
        if (meo_p0__context_destroy(failed_context) != MEO_LIBRARY_OK) abort();
        return 1;
    }
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, export_thread, NULL, 0, NULL);
    if (!thread) {
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, export_thread, NULL)) {
#endif
        fputs("could not create library export thread\n", stderr);
        if (meo_p0__context_destroy(failed_context) != MEO_LIBRARY_OK ||
            meo_p0__context_destroy(other) != MEO_LIBRARY_OK) abort();
        return 1;
    }
    int observed = 0;
    for (unsigned i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(&phase, memory_order_acquire) == 1) {
            observed = 1;
            break;
        }
        pause_briefly();
    }
    if (!observed) {
        fputs("library native release did not block\n", stderr);
        abort();
    }

    int complete = published && published->count == 2 &&
        published->resources[0] && published->resources[1];
    int state_valid = 0;
    if (complete) {
        ReclamationRecord *record = published;
        MeoRuntimeState *runtime = record->runtime;
        state_valid = runtime == &failed_context->runtime &&
            has_object(runtime, &record->resources[0]->header) &&
            has_object(runtime, &record->resources[1]->header) &&
            runtime->owners && runtime->owners->object == &record->resources[1]->header &&
            runtime->fatal_cleanup_active && !runtime->fatal_failed && runtime->fatal_boundary &&
            runtime->debug_live_allocations == 2 &&
            !record->resources[0]->handle && record->resources[0]->view_epoch == 1 &&
            record->resources[1]->handle == &handles[1] &&
            releases[0] == 1 && releases[1] == 0 && fatal_output == 123;
        if (allocation_mode)
            state_valid = state_valid && injected_failures == 1;
    }
    int64_t busy_output = 456, other_output = 0;
    int32_t busy_status = meo_p0__meo_block_ping(failed_context, &busy_output);
    int32_t other_status = meo_p0__meo_block_ping(other, &other_output);
    atomic_store_explicit(&phase, 2, memory_order_release);
#ifdef _WIN32
    if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(thread)) {
        fputs("could not join library export thread\n", stderr);
        return 1;
    }
#else
    if (pthread_join(thread, NULL)) {
        fputs("could not join library export thread\n", stderr);
        return 1;
    }
#endif
    int64_t poisoned_output = 789, other_again = 0;
    int32_t poisoned_status = meo_p0__meo_block_ping(failed_context, &poisoned_output);
    int32_t other_again_status = meo_p0__meo_block_ping(other, &other_again);
    int cleaned = !failed_context->runtime.debug_live_allocations &&
        !failed_context->runtime.debug_live_weak_controls &&
        !failed_context->runtime.debug_live_weak_entries;
    int32_t destroy_failed = meo_p0__context_destroy(failed_context);
    int32_t destroy_other = meo_p0__context_destroy(other);
    if (!complete) {
        fputs("library reclamation record incomplete\n", stderr);
        return 1;
    }
    if (!state_valid || busy_status != MEO_LIBRARY_BUSY || busy_output != 456 ||
        other_status != MEO_LIBRARY_OK || other_output != 73 ||
        fatal_status != MEO_LIBRARY_FATAL || fatal_output != 123 ||
        poisoned_status != MEO_LIBRARY_FAILED || poisoned_output != 789 ||
        other_again_status != MEO_LIBRARY_OK || other_again != 73 ||
        releases[0] != 1 || releases[1] != 1 || !cleaned ||
        (allocation_mode && injected_failures != 1) ||
        destroy_failed != MEO_LIBRARY_OK || destroy_other != MEO_LIBRARY_OK) {
        fputs("library blocked-fatal cleanup mismatch\n", stderr);
        return 1;
    }
    puts("PASS blocked library fatal poisons only its context and preserves outputs");
    return 0;
}
