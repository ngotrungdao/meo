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

struct MeoTypeInfo;
union MeoAllocation;
static void probe_note_allocation_type(const struct MeoTypeInfo *type) {
    (void)type;
}
static void probe_before_reclaim_free(union MeoAllocation *node);

#define main meo_generated_program_main
#include "program.c"
#undef main

typedef struct ReclamationRecord {
    MeoNativeResource *resources[2];
} ReclamationRecord;

static _Atomic int phase, reader_held, retired_while_held, acquisition_attempted;
static _Atomic int wait_observed, premature_reclaim, reader_done;
static _Atomic int second_ready, second_go, second_done, second_ok;
static _Atomic unsigned observed_reader_counts;
static atomic_flag publication_lock = ATOMIC_FLAG_INIT;
static ReclamationRecord *published;
static MeoAllocation *protected_node;
static int handles[2];
static unsigned releases[2];
static unsigned reader_leases;
static int race_mode;

static void pause_briefly(void) {
#ifdef _WIN32
    Sleep(1);
#else
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
#endif
}

static void lock_publication(void) {
    while (atomic_flag_test_and_set_explicit(&publication_lock, memory_order_acquire))
        pause_briefly();
}

static void unlock_publication(void) {
    atomic_flag_clear_explicit(&publication_lock, memory_order_release);
}

static void lock_after_contention(_Atomic int *signal, int value) {
    if (!atomic_flag_test_and_set_explicit(&publication_lock, memory_order_acquire)) {
        unlock_publication();
        fputs("expected publication lock contention\n", stderr);
        abort();
    }
    atomic_store_explicit(signal, value, memory_order_release);
    lock_publication();
}

static void probe_before_reclaim_free(MeoAllocation *node) {
    if (node != protected_node)
        return;
    protected_node = NULL;
    if (race_mode == 1 || race_mode == 3) {
        lock_after_contention(&phase, 3);
        published = NULL;
        unlock_publication();
        atomic_store_explicit(&phase, 4, memory_order_release);
#ifndef MEO_PROBE_SKIP_READER_WAIT
        for (;;) {
            lock_publication();
            unsigned readers = reader_leases;
            unlock_publication();
            if (!readers)
                break;
#ifdef MEO_PROBE_STOP_AFTER_ONE
            if (race_mode == 3 && readers == 1)
                break;
#endif
            if (readers <= 2)
                atomic_fetch_or_explicit(&observed_reader_counts, 1u << readers,
                                         memory_order_release);
            atomic_store_explicit(&wait_observed, 1, memory_order_release);
            pause_briefly();
        }
#endif
#ifndef MEO_PROBE_LATE_ACQUISITION
        lock_publication();
        unsigned readers = reader_leases;
        unlock_publication();
        if (readers)
            atomic_store_explicit(&premature_reclaim, 1, memory_order_release);
        while (!atomic_load_explicit(&reader_done, memory_order_acquire))
            pause_briefly();
#endif
        return;
    }
    if (race_mode == 2) {
        lock_publication();
        published = NULL;
        atomic_store_explicit(&phase, 3, memory_order_release);
        while (!atomic_load_explicit(&acquisition_attempted, memory_order_acquire))
            pause_briefly();
        unlock_publication();
        return;
    }
    atomic_store_explicit(&phase, 3, memory_order_release);
#ifdef MEO_PROBE_NO_RETIRE_GUARD
    if (atomic_load_explicit(&reader_held, memory_order_acquire))
        atomic_store_explicit(&retired_while_held, 1, memory_order_release);
#else
    while (atomic_load_explicit(&reader_held, memory_order_acquire))
        pause_briefly();
#endif
}

static int64_t release_handle(void *handle) {
    if (handle == &handles[0]) {
        ++releases[0];
        atomic_store_explicit(&phase, 1, memory_order_release);
        while (atomic_load_explicit(&phase, memory_order_acquire) == 1)
            pause_briefly();
    } else if (handle == &handles[1]) {
        ++releases[1];
    } else {
        fputs("unexpected retirement probe handle\n", stderr);
        abort();
    }
    return 0;
}

void *meo_block_open(int index) { (void)index; abort(); }
int meo_block_release(void *handle) { (void)handle; abort(); }
void meo_block_before_failure(void) { abort(); }
void meo_block_before_allocation(void) { abort(); }
int64_t meo_block_mode(void) { abort(); }

static void run_cleanup(void) {
    MeoOwner list_owner;
    ReclamationRecord record = {0};
    MeoEmbeddedList *list = meo_list_new_owner(&list_owner, &meo_native_resource_type);
    list->items = calloc(2, sizeof(*list->items));
    if (!list->items) {
        fputs("retirement probe list allocation failed\n", stderr);
        abort();
    }
    list->count = list->capacity = 2;
    for (size_t i = 0; i < 2; ++i) {
        MeoNativeResource *resource = (MeoNativeResource *)meo_allocate_object(&meo_native_resource_type);
        if (!resource) {
            fputs("retirement probe resource allocation failed\n", stderr);
            abort();
        }
        resource->handle = &handles[i];
        resource->release_status = release_handle;
        meo_link_child(&list->header, &resource->header);
        list->items[i] = &resource->header;
        record.resources[i] = resource;
    }
    meo_validate_runtime(1);
    protected_node = meo_allocation(&record.resources[0]->header);
    published = &record;
    if (meo_list_clear(list) != MEO_EMBED_OK) {
        fputs("retirement probe list clear failed\n", stderr);
        abort();
    }
    if (!race_mode)
        published = NULL;
    meo_cleanup_to(NULL);
    meo_validate_runtime(1);
    if (meo_debug_live_allocations || meo_debug_live_weak_controls ||
        meo_debug_live_weak_entries) {
        fputs("retirement probe runtime allocations retained\n", stderr);
        abort();
    }
    atomic_store_explicit(&phase, race_mode ? 5 : 4, memory_order_release);
}

#ifdef _WIN32
static DWORD WINAPI cleanup_thread(void *argument) {
    (void)argument;
    run_cleanup();
    return 0;
}
#else
static void *cleanup_thread(void *argument) {
    (void)argument;
    run_cleanup();
    return NULL;
}
#endif

static int wait_for_phase(int target) {
    for (unsigned i = 0; i < 10000; ++i) {
        int current = atomic_load_explicit(&phase, memory_order_acquire);
        if (current >= target)
            return current;
        pause_briefly();
    }
    fputs("retirement probe timed out\n", stderr);
    abort();
}

static int wait_for_retirement_decision(void) {
    for (unsigned i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(&premature_reclaim, memory_order_acquire))
            return 0;
        if (atomic_load_explicit(&wait_observed, memory_order_acquire))
            return 1;
        pause_briefly();
    }
    fputs("retirement wait observation timed out\n", stderr);
    abort();
}

static int wait_for_reader_count(unsigned count) {
    for (unsigned i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(&premature_reclaim, memory_order_acquire))
            return 0;
        if (atomic_load_explicit(&observed_reader_counts, memory_order_acquire) & (1u << count))
            return 1;
        pause_briefly();
    }
    fputs("retirement reader-count observation timed out\n", stderr);
    abort();
}

static void wait_for_signal(_Atomic int *signal) {
    for (unsigned i = 0; i < 10000; ++i) {
        if (atomic_load_explicit(signal, memory_order_acquire))
            return;
        pause_briefly();
    }
    fputs("retirement reader signal timed out\n", stderr);
    abort();
}

static int record_intact(ReclamationRecord *held) {
    return meo_debug_has_object(&held->resources[0]->header) &&
           meo_debug_has_object(&held->resources[1]->header) &&
           !held->resources[0]->handle && held->resources[0]->view_epoch == 1 &&
           held->resources[1]->handle == &handles[1] &&
           releases[0] == 1 && releases[1] == 0;
}

static void run_second_reader(void) {
    lock_publication();
    ReclamationRecord *held = published;
    if (!held) {
        fputs("second reader could not acquire the published record\n", stderr);
        abort();
    }
    ++reader_leases;
    unlock_publication();
    atomic_store_explicit(&second_ready, 1, memory_order_release);
    wait_for_signal(&second_go);
    if (atomic_load_explicit(&second_go, memory_order_acquire) == 1)
        atomic_store_explicit(&second_ok, record_intact(held), memory_order_release);
    lock_publication();
    --reader_leases;
    unlock_publication();
    atomic_store_explicit(&second_done, 1, memory_order_release);
}

#ifdef _WIN32
static DWORD WINAPI second_reader_thread(void *argument) {
    (void)argument;
    run_second_reader();
    return 0;
}
#else
static void *second_reader_thread(void *argument) {
    (void)argument;
    run_second_reader();
    return NULL;
}
#endif

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--acquire-first"))
        race_mode = 1;
    else if (argc == 2 && !strcmp(argv[1], "--retire-first"))
        race_mode = 2;
    else if (argc == 2 && !strcmp(argv[1], "--two-readers"))
        race_mode = 3;
    else if (argc != 1) {
        fputs("invalid retirement probe mode\n", stderr);
        return 1;
    }
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, cleanup_thread, NULL, 0, NULL);
    if (!thread) {
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, cleanup_thread, NULL)) {
#endif
        fputs("could not create retirement cleanup thread\n", stderr);
        return 1;
    }
    if (wait_for_phase(1) != 1 || !published ||
        !published->resources[0] || !published->resources[1]) {
        fputs("retirement record was not published\n", stderr);
        abort();
    }
    int observed;
    if (race_mode == 1) {
        lock_publication();
        if (!published) {
            fputs("reader could not find the published record\n", stderr);
            abort();
        }
#ifndef MEO_PROBE_LATE_ACQUISITION
        ReclamationRecord *held = published;
        ++reader_leases;
#endif
        atomic_store_explicit(&phase, 2, memory_order_release);
        if (wait_for_phase(3) != 3) {
            fputs("retirement did not contend with acquisition\n", stderr);
            abort();
        }
        unlock_publication();
#ifdef MEO_PROBE_LATE_ACQUISITION
        wait_for_phase(5);
        lock_publication();
        ++reader_leases;
        observed = published == NULL;
        --reader_leases;
        unlock_publication();
#else
        int waited = wait_for_retirement_decision();
        observed = waited && record_intact(held);
        lock_publication();
        --reader_leases;
        unlock_publication();
        atomic_store_explicit(&reader_done, 1, memory_order_release);
#endif
    } else if (race_mode == 2) {
        atomic_store_explicit(&phase, 2, memory_order_release);
        if (wait_for_phase(3) != 3) {
            fputs("retirement did not hold the publication lock\n", stderr);
            abort();
        }
        lock_after_contention(&acquisition_attempted, 1);
        observed = published == NULL;
        unlock_publication();
    } else if (race_mode == 3) {
        lock_publication();
        ReclamationRecord *held = published;
        if (!held) {
            fputs("first reader could not acquire the published record\n", stderr);
            abort();
        }
        ++reader_leases;
        unlock_publication();
#ifdef _WIN32
        HANDLE second = CreateThread(NULL, 0, second_reader_thread, NULL, 0, NULL);
        if (!second) {
#else
        pthread_t second;
        if (pthread_create(&second, NULL, second_reader_thread, NULL)) {
#endif
            fputs("could not create second reader thread\n", stderr);
            abort();
        }
        wait_for_signal(&second_ready);
        lock_publication();
        atomic_store_explicit(&phase, 2, memory_order_release);
        if (wait_for_phase(3) != 3) {
            fputs("retirement did not contend with both readers\n", stderr);
            abort();
        }
        unlock_publication();
        int saw_two = wait_for_reader_count(2);
        atomic_store_explicit(&second_go, saw_two ? 1 : 2, memory_order_release);
        wait_for_signal(&second_done);
        int saw_one = saw_two && wait_for_reader_count(1);
        observed = saw_one && atomic_load_explicit(&second_ok, memory_order_acquire) &&
                   record_intact(held);
        lock_publication();
        --reader_leases;
        unlock_publication();
        atomic_store_explicit(&reader_done, 1, memory_order_release);
#ifdef _WIN32
        if (WaitForSingleObject(second, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(second)) {
            fputs("could not join second reader thread\n", stderr);
            return 1;
        }
#else
        if (pthread_join(second, NULL)) {
            fputs("could not join second reader thread\n", stderr);
            return 1;
        }
#endif
    } else {
#ifndef MEO_PROBE_NO_RETIRE_GUARD
        ReclamationRecord *held = published;
#endif
        atomic_store_explicit(&reader_held, 1, memory_order_release);
        atomic_store_explicit(&phase, 2, memory_order_release);
#ifdef MEO_PROBE_NO_RETIRE_GUARD
        wait_for_phase(4);
        observed = atomic_load_explicit(&retired_while_held, memory_order_acquire);
#else
        int reached = wait_for_phase(3);
        observed = reached == 3 && record_intact(held);
#endif
        atomic_store_explicit(&reader_held, 0, memory_order_release);
    }
#ifdef _WIN32
    if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0 || !CloseHandle(thread)) {
        fputs("could not join retirement cleanup thread\n", stderr);
        return 1;
    }
#else
    if (pthread_join(thread, NULL)) {
        fputs("could not join retirement cleanup thread\n", stderr);
        return 1;
    }
#endif
#ifdef MEO_PROBE_NO_RETIRE_GUARD
    if (!race_mode && observed) {
        fputs("reclamation completed while reader held a record\n", stderr);
        return 1;
    }
#endif
#ifdef MEO_PROBE_LATE_ACQUISITION
    if (race_mode == 1 && observed) {
        fputs("reader registered after record retirement\n", stderr);
        return 1;
    }
#endif
    if ((race_mode == 1 || race_mode == 3) &&
        atomic_load_explicit(&premature_reclaim, memory_order_acquire)) {
        fputs("retirement bypassed an active reader lease\n", stderr);
        return 1;
    }
    if (!observed || releases[0] != 1 || releases[1] != 1 ||
        atomic_load_explicit(&phase, memory_order_acquire) != (race_mode ? 5 : 4)) {
        fputs("retirement observation failed\n", stderr);
        return 1;
    }
    puts(race_mode == 1 ? "PASS reader acquisition wins before retirement" :
         race_mode == 2 ? "PASS retirement rejects a waiting reader" :
         race_mode == 3 ? "PASS retirement waits for both readers" :
         "PASS reclamation waits for the record reader before freeing");
    return 0;
}
