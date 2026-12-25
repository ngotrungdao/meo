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
    MeoEmbeddedList *list;
    MeoNativeResource *resources[2];
    MeoWeakControl *weak[2];
    size_t count;
} ReclamationRecord;

static _Atomic int phase;
static ReclamationRecord *published;
static ReclamationRecord *building_record;
static int handles[2];
static unsigned releases[2];
static int fatal_mode, generated_mode, generated_allocation_mode, fatal_started, fatal_observation;

#ifdef MEO_PROBE_RELAXED_SYNC
#define MEO_PROBE_ACQUIRE memory_order_relaxed
#define MEO_PROBE_RELEASE memory_order_relaxed
#else
#define MEO_PROBE_ACQUIRE memory_order_acquire
#define MEO_PROBE_RELEASE memory_order_release
#endif

static void pause_briefly(void) {
#ifdef _WIN32
    Sleep(1);
#else
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
#endif
}

static int64_t release_handle(void *handle) {
    if (handle == &handles[0]) {
        ++releases[0];
        atomic_store_explicit(&phase, 1, MEO_PROBE_RELEASE);
        while (atomic_load_explicit(&phase, MEO_PROBE_ACQUIRE) == 1)
            pause_briefly();
    } else if (handle == &handles[1]) {
        ++releases[1];
    } else {
        fputs("unexpected native handle\n", stderr);
        abort();
    }
    return 0;
}

void *meo_block_open(int index) {
    if (index < 0 || index >= 2) {
        fputs("invalid generated native handle\n", stderr);
        abort();
    }
    return &handles[index];
}

int meo_block_release(void *handle) {
    return (int)release_handle(handle);
}

void meo_block_before_failure(void) {
    if (!building_record) {
        fputs("missing generated cleanup record\n", stderr);
        abort();
    }
    for (MeoOwner *owner = meo_owners; owner; owner = owner->previous) {
        if (!owner->object || owner->object->type != &meo_native_resource_type)
            continue;
        MeoNativeResource *resource = (MeoNativeResource *)owner->object;
        for (size_t i = 0; i < 2; ++i)
            if (resource->handle == &handles[i])
                building_record->resources[i] = resource;
    }
    if (!building_record->resources[0] || !building_record->resources[1]) {
        fputs("generated native resources not found\n", stderr);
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
    fatal_started = 1;
}

void meo_block_before_allocation(void) {
    meo_block_before_failure();
    atomic_store_explicit(&fail_next_allocation, 1, memory_order_relaxed);
}

int64_t meo_block_mode(void) {
    return generated_allocation_mode;
}

static void run_cleanup(void) {
    MeoOwner list_owner, weak_owners[2];
    MeoWeakControl *weak[2];
    ReclamationRecord record = {0};
    record.list = meo_list_new_owner(&list_owner, &meo_native_resource_type);
    record.list->items = calloc(2, sizeof(*record.list->items));
    if (!record.list->items) {
        fputs("probe list allocation failed\n", stderr);
        abort();
    }
    record.list->count = record.list->capacity = 2;
    for (size_t i = 0; i < 2; ++i) {
        MeoNativeResource *resource = (MeoNativeResource *)meo_allocate_object(&meo_native_resource_type);
        if (!resource) {
            fputs("probe resource allocation failed\n", stderr);
            abort();
        }
        resource->handle = &handles[i];
        resource->release_status = release_handle;
        meo_link_child(&record.list->header, &resource->header);
        record.list->items[i] = &resource->header;
        record.resources[i] = resource;
        weak[i] = meo_weak_from_owner(&resource->header);
        meo_track_weak(&weak_owners[i], &weak[i]);
        record.weak[i] = weak[i];
    }
    meo_validate_runtime(1);
    record.count = 2;
#ifdef MEO_PROBE_OMIT_DETACHED
    record.count = 1;
#endif
    published = &record;
#ifdef MEO_PROBE_RETIRE_EARLY
    published = NULL;
#endif
    if (meo_list_clear(record.list) != MEO_EMBED_OK) {
        fputs("probe list clear failed\n", stderr);
        abort();
    }
    published = NULL;
    meo_cleanup_to(NULL);
    meo_validate_runtime(1);
    if (meo_debug_live_allocations || meo_debug_live_weak_controls ||
        meo_debug_live_weak_entries) {
        fputs("probe runtime allocations retained\n", stderr);
        abort();
    }
}

static void check_fatal_exit(void) {
    if (!fatal_started || !fatal_observation || releases[0] != 1 || releases[1] != 1 ||
        meo_owners || !meo_static_cleanup_done || meo_debug_live_allocations ||
        meo_debug_live_weak_controls || meo_debug_live_weak_entries ||
        (generated_allocation_mode && injected_failures != 1)) {
        fputs("fatal cleanup observation failed\n", stderr);
        _Exit(97);
    }
    puts("PASS actual fatal cleanup waits for native release and completes");
}

static void run_fatal_cleanup(void) {
    MeoOwner weak_owners[2], resource_owners[2];
    MeoWeakControl *weak[2] = {NULL, NULL};
    ReclamationRecord record = {0};
    for (size_t i = 0; i < 2; ++i)
        meo_track_weak(&weak_owners[i], &weak[i]);
    for (int i = 1; i >= 0; --i) {
        MeoNativeResource *resource = meo_native_resource_new_status(
            &resource_owners[i], NULL, release_handle);
        resource->handle = &handles[i];
        weak[i] = meo_weak_from_owner(&resource->header);
        record.resources[i] = resource;
        record.weak[i] = weak[i];
    }
    meo_validate_runtime(1);
    record.count = 2;
#ifdef MEO_PROBE_OMIT_DETACHED
    record.count = 1;
#endif
    published = &record;
#ifdef MEO_PROBE_RETIRE_EARLY
    published = NULL;
#endif
    fatal_started = 1;
    meo_cleanup_and_exit();
    fputs("fatal cleanup unexpectedly returned\n", stderr);
    abort();
}

static void run_generated_fatal(void) {
    ReclamationRecord record = {0};
    building_record = &record;
    meo_generated_program_main();
    fputs("generated fatal failure unexpectedly returned\n", stderr);
    abort();
}

#ifdef _WIN32
static DWORD WINAPI cleanup_thread(void *argument) {
    (void)argument;
    if (generated_mode) run_generated_fatal();
    else if (fatal_mode) run_fatal_cleanup();
    else run_cleanup();
    return 0;
}
#else
static void *cleanup_thread(void *argument) {
    (void)argument;
    if (generated_mode) run_generated_fatal();
    else if (fatal_mode) run_fatal_cleanup();
    else run_cleanup();
    return NULL;
}
#endif

int main(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "--fatal") == 0 ||
                      strcmp(argv[1], "--generated-fatal") == 0 ||
                      strcmp(argv[1], "--generated-allocation") == 0)) {
        fatal_mode = 1;
        generated_allocation_mode = strcmp(argv[1], "--generated-allocation") == 0;
        generated_mode = generated_allocation_mode || strcmp(argv[1], "--generated-fatal") == 0;
        if (atexit(check_fatal_exit)) {
            fputs("could not register fatal cleanup check\n", stderr);
            return 1;
        }
    } else if (argc != 1) {
        fputs("usage: blocked-release-probe [--fatal|--generated-fatal|--generated-allocation]\n", stderr);
        return 2;
    }
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, cleanup_thread, NULL, 0, NULL);
    if (!thread) {
        fputs("could not create cleanup thread\n", stderr);
        return 1;
    }
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, cleanup_thread, NULL)) {
        fputs("could not create cleanup thread\n", stderr);
        return 1;
    }
#endif
    int observed = 0;
    for (unsigned i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(&phase, MEO_PROBE_ACQUIRE) == 1) {
            observed = 1;
            break;
        }
        pause_briefly();
    }
    if (!observed) {
        fputs("native release did not block\n", stderr);
        abort();
    }

    int complete = published && published->count == 2 &&
        published->resources[0] && published->resources[1];
    int state_valid = 0;
    if (complete) {
        ReclamationRecord *record = published;
        state_valid = meo_debug_has_object(&record->resources[0]->header) &&
            meo_debug_has_object(&record->resources[1]->header) &&
            !meo_allocation(&record->resources[0]->header)->links.parent &&
            !meo_allocation(&record->resources[1]->header)->links.parent &&
            !record->resources[0]->handle && record->resources[0]->view_epoch == 1 &&
            record->resources[1]->handle == &handles[1] &&
            record->resources[1]->view_epoch == 0 &&
            releases[0] == 1 && releases[1] == 0;
        if (fatal_mode) {
            state_valid = state_valid && fatal_started && !record->list &&
                meo_owners && meo_owners->object == &record->resources[1]->header &&
                !meo_static_cleanup_done && meo_debug_live_allocations == 2;
            if (generated_allocation_mode)
                state_valid = state_valid && injected_failures == 1;
            if (!generated_mode)
                state_valid = state_valid && !record->weak[0]->object &&
                    record->weak[1]->object == &record->resources[1]->header;
        } else {
            state_valid = state_valid && !record->list->items &&
                !record->list->count && !record->weak[0]->object &&
                !record->weak[1]->object;
        }
    }
    fatal_observation = complete && state_valid;
    atomic_store_explicit(&phase, 2, MEO_PROBE_RELEASE);
#ifdef _WIN32
    if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(thread)) {
        fputs("could not join cleanup thread\n", stderr);
        return 1;
    }
#else
    if (pthread_join(thread, NULL)) {
        fputs("could not join cleanup thread\n", stderr);
        return 1;
    }
#endif
    if (!complete) {
        fputs("in-progress reclamation record incomplete\n", stderr);
        return 1;
    }
    if (!state_valid || releases[0] != 1 || releases[1] != 1) {
        fputs("blocked-release cleanup state mismatch\n", stderr);
        return 1;
    }
    puts("PASS blocked release tracks both detached resources and completes cleanup");
    return 0;
}
