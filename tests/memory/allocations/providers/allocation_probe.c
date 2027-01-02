#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#if (defined(MEO_SOCKET_PROBE) || defined(MEO_TCP_PROBE)) && defined(_WIN32)
#include <winsock2.h>
#endif
#if defined(COMPILER_PROBE) && defined(_WIN32)
#include <process.h>
#define probe_exit _exit
#elif defined(_WIN32)
#include <windows.h>
#define probe_exit ExitProcess
#else
#include <unistd.h>
#define probe_exit _exit
#endif

#if defined(MEO_AUTHOR_MATRIX)
/* A full author replay can hold the submitted review and fresh AST together. */
static void *live[1048576];
#elif defined(COMPILER_PROBE) || defined(MEO_AST_PROFILE)
/* Compiler packages and whole Clang ASTs can retain many small strings. */
static void *live[32768];
#else
static void *live[2048];
#endif
static size_t live_sizes[sizeof(live) / sizeof(live[0])];
static size_t live_count;
#ifdef MEO_AUTHOR_MATRIX
/* Bucket links use slot + 1 so zero is always the end of the chain.
   The dense ledger remains authoritative for counts, sizes and cleanup. */
static unsigned buckets[65536], links[sizeof(live) / sizeof(live[0])];
static unsigned *ledger_slot(void *ptr) {
    unsigned *slot = &buckets[((uintptr_t)ptr >> 4) % 65536];
    while (*slot && live[*slot - 1] != ptr) slot = &links[*slot - 1];
    return slot;
}
static void ledger_add(size_t i) {
    unsigned *slot = ledger_slot(live[i]);
    if (*slot) abort();
    *slot = (unsigned)i + 1;
    links[i] = 0;
}
static void ledger_remove(size_t i) {
    unsigned *slot = ledger_slot(live[i]);
    if (*slot != i + 1) abort();
    *slot = links[i];
}
#endif
static size_t live_bytes;
static size_t peak_live_bytes;
static size_t total_allocations;
static size_t total_frees;
static unsigned attempts;
static unsigned fail_at;
static int fail_continuously;
#ifdef MEO_COUNT_ATTEMPTS
static int report_attempts;
#endif

static int fail_allocation(void) {
    ++attempts;
#ifdef MEO_REPORT_DENIAL
    if (attempts == fail_at) fprintf(stderr, "denied allocation %u\n", attempts);
#endif
#ifdef MEO_PROBE_FAIL_RESERVATION
    if (MEO_PROBE_FAIL_RESERVATION()) return 1;
#endif
    return attempts == fail_at || (fail_continuously && attempts > fail_at);
}
#ifdef COLLECTION_CLEANUP_PROBE
static void check_collection_cleanup_checkpoint(size_t count, size_t size);
#endif
#ifdef COLLECTION_REPLACEMENT_PROBE
static void check_collection_replacement_checkpoint(size_t count, size_t size);
static void check_collection_replacement_failure(void);
#endif
#ifdef EXPECT_EMPTY_BEFORE_CALLOC_AFTER
static int scope_checkpoint_seen;
#endif

static void *track(void *pointer, size_t size) {
    if (!pointer)
        return NULL;
    if (size > SIZE_MAX - live_bytes) {
        fputs("allocation accounting overflow\n", stderr);
        probe_exit(96);
    }
    if (live_count == sizeof(live) / sizeof(live[0])) {
        fputs("allocation probe capacity exceeded\n", stderr);
        probe_exit(96);
    }
#ifdef MEO_PROBE_TRACK
    MEO_PROBE_TRACK(live_count, size);
#endif
    live[live_count] = pointer;
#ifdef MEO_AUTHOR_MATRIX
    ledger_add(live_count);
#endif
    live_sizes[live_count++] = size;
    live_bytes += size;
    ++total_allocations;
    if (live_bytes > peak_live_bytes)
        peak_live_bytes = live_bytes;
    return pointer;
}

static void *probe_malloc(size_t size) {
#ifdef COLLECTION_REPLACEMENT_PROBE
    if (attempts + 1 == fail_at)
        check_collection_replacement_failure();
#endif
#ifdef EXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER
    if (attempts == EXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER && live_count != 1) {
        fputs("old weak block survived scope exit\n", stderr);
        probe_exit(95);
    }
#endif
    if (fail_allocation())
        return NULL;
    return track(malloc(size), size);
}

#ifdef MEO_REST_RESIZE_PROBE
static int deny_download_growth(size_t count, size_t size);
#endif
static void *probe_calloc(size_t count, size_t size) {
#ifdef MEO_REST_RESIZE_PROBE
    if (deny_download_growth(count, size)) {
        fputs("deny download resize\n", stderr);
        return NULL;
    }
#endif
#ifdef UTF8_SPLIT_PROBE
    /* The fixture owns one large input. NativeBuffer requests calloc(length, 1). */
    static int input_seen;
    if (size == 1 && count > 4 && (count != 65536 || input_seen++)) {
        fprintf(stderr, "oversized streaming scratch buffer: %zu bytes\n", count);
        probe_exit(95);
    }
#endif
#ifdef COLLECTION_CLEANUP_PROBE
    check_collection_cleanup_checkpoint(count, size);
#endif
#ifdef COLLECTION_REPLACEMENT_PROBE
    check_collection_replacement_checkpoint(count, size);
#endif
#ifdef EXPECT_EMPTY_BEFORE_CALLOC_AFTER
    if (attempts == EXPECT_EMPTY_BEFORE_CALLOC_AFTER) {
        if (live_count || live_bytes) {
            fprintf(stderr, "live allocations after scope exit: %zu blocks, %zu bytes\n",
                    live_count, live_bytes);
            probe_exit(95);
        }
        scope_checkpoint_seen = 1;
    }
#endif
    if (fail_allocation())
        return NULL;
    void *pointer = calloc(count, size);
    if (pointer && count && size > SIZE_MAX / count) {
        free(pointer);
        fputs("calloc size overflow in allocation probe\n", stderr);
        probe_exit(96);
    }
    return track(pointer, count * size);
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    /* Arena cleanup usually frees in reverse order. Keep a dense
       prefix so arbitrary release order still detects double frees. */
#ifdef MEO_AUTHOR_MATRIX
    size_t slot = *ledger_slot(pointer);
    if (slot) {
        size_t i = slot - 1;
#else
    for (size_t i = live_count; i-- > 0;) {
#endif
        if (live[i] == pointer) {
            if (live_bytes < live_sizes[i]) {
                fputs("allocation accounting underflow\n", stderr);
                probe_exit(97);
            }
#ifdef MEO_PROBE_UNTRACK
            MEO_PROBE_UNTRACK(i, live_count - 1, pointer, live_sizes[i]);
#endif
            live_bytes -= live_sizes[i];
            --live_count;
#ifdef MEO_AUTHOR_MATRIX
            ledger_remove(i);
            if (i != live_count) ledger_remove(live_count);
#endif
            live[i] = live[live_count];
#ifdef MEO_AUTHOR_MATRIX
            if (i != live_count) ledger_add(i);
#endif
            live_sizes[i] = live_sizes[live_count];
            live[live_count] = NULL;
            live_sizes[live_count] = 0;
            ++total_frees;
            free(pointer);
            return;
        }
    }
    fputs("untracked or double free\n", stderr);
    probe_exit(97);
}

static void check_cleanup(void) {
#ifdef MEO_REPORT_LIVE_BYTES
    fprintf(stderr, "peak %zu final %zu\n", peak_live_bytes, live_bytes);
#endif
#ifdef MEO_COUNT_ATTEMPTS
    if (report_attempts) fprintf(stderr, "allocation attempts %u\n", attempts);
#endif
#ifdef MEO_CHECK_LAST_ALLOCATION
    if (fail_at && attempts != fail_at) {
        fprintf(stderr, "expected last allocation attempt %u, saw %u\n", fail_at, attempts);
        probe_exit(96);
    }
#endif
    int leaked = 0;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); i++) {
        if (live[i]) {
            fprintf(stderr, "live allocation at exit: %zu bytes\n", live_sizes[i]);
            leaked = 1;
        }
    }
    if (leaked || live_count || live_bytes || total_allocations != total_frees) {
        fprintf(stderr,
                "allocation accounting mismatch: %zu blocks, %zu bytes live; "
                "peak %zu bytes; %zu allocations, %zu frees\n",
                live_count, live_bytes, peak_live_bytes, total_allocations, total_frees);
        probe_exit(98);
    }
#ifdef MEO_REQUIRE_DENIAL
    if (fail_at && attempts < fail_at) {
        fprintf(stderr, "missed denial %u after %u attempts\n", fail_at, attempts);
        probe_exit(95);
    }
#endif
}

#ifdef ISOLATE_PROBE
#ifdef _WIN32
static SRWLOCK ledger = SRWLOCK_INIT;
static void ledger_lock(void) { AcquireSRWLockExclusive(&ledger); }
static void ledger_unlock(void) { ReleaseSRWLockExclusive(&ledger); }
#else
#include <pthread.h>
static pthread_mutex_t ledger = PTHREAD_MUTEX_INITIALIZER;
static void ledger_lock(void) { if (pthread_mutex_lock(&ledger)) abort(); }
static void ledger_unlock(void) { if (pthread_mutex_unlock(&ledger)) abort(); }
#endif
static void *locked_malloc(size_t size) {
    ledger_lock();
    void *ptr = probe_malloc(size);
    ledger_unlock();
    return ptr;
}
static void *locked_calloc(size_t count, size_t size) {
    ledger_lock();
    void *ptr = probe_calloc(count, size);
    ledger_unlock();
    return ptr;
}
static void locked_free(void *ptr) {
    ledger_lock();
    probe_free(ptr);
    ledger_unlock();
}
static void *locked_realloc(void *ptr, size_t size) {
    ledger_lock();
    size_t i = 0;
    while (i < live_count && live[i] != ptr) ++i;
    if (i == live_count || !size) abort();
    void *next = fail_allocation() ? NULL : realloc(ptr, size);
    if (next) {
        live_bytes = live_bytes - live_sizes[i] + size;
        live_sizes[i] = size;
        live[i] = next;
        if (peak_live_bytes < live_bytes) peak_live_bytes = live_bytes;
    }
    ledger_unlock();
    return next;
}
#define realloc locked_realloc
#define malloc locked_malloc
#define calloc locked_calloc
#define free locked_free
#else
#ifdef MEO_TRACK_REALLOC
static void *probe_realloc(void *ptr, size_t size) {
    if (!ptr) return probe_malloc(size);
    if (!size) { probe_free(ptr); return NULL; }
#ifdef MEO_AUTHOR_MATRIX
    size_t i = *ledger_slot(ptr);
    if (!i) abort();
    --i;
#else
    size_t i = 0;
    while (i < live_count && live[i] != ptr) ++i;
    if (i == live_count) abort();
#endif
    if (fail_allocation()) return NULL;
#ifdef MEO_AUTHOR_MATRIX
    ledger_remove(i);
#endif
    void *next = realloc(ptr, size);
#ifdef MEO_AUTHOR_MATRIX
    if (next) live[i] = next;
    ledger_add(i);
#endif
    if (next) {
        live_bytes = live_bytes - live_sizes[i] + size;
        live_sizes[i] = size;
        live[i] = next;
        if (peak_live_bytes < live_bytes) peak_live_bytes = live_bytes;
    }
    return next;
}
#define realloc probe_realloc
#endif
#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#endif
#ifndef ALLOCATION_PROBE_SELF_TEST
#ifdef COMPILER_PROBE
#ifdef GENERIC_CONTRACT_PROBE
#define emit_program probe_emit_program
#endif
#include "core/compiler.c"
#ifdef GENERIC_CONTRACT_PROBE
#undef emit_program
void emit_program(MeoSourceBuild *build);

void probe_emit_program(MeoSourceBuild *build) {
    Token name = {NAME, "ContractProbe", 1, NULL};
    Class *owner = find_class(name);
    if (!owner)
        fail("missing generic contract probe class");
    Function *child = find_method(owner, "child"), *parent = find_method(owner, "parent");
    Function *integer = find_method(owner, "integer"), *numeric = find_method(owner, "numeric");
    Function *dependent = find_method(owner, "dependent"), *wider = find_method(owner, "wider");
    Function *reader = find_method(owner, "reader"), *object = find_method(owner, "object");
    if (!generic_method_signature_matches(child, parent) ||
        generic_method_constraints_relation(child, parent) != GENERIC_CONSTRAINTS_COMPATIBLE ||
        generic_method_constraints_relation(integer, numeric) != GENERIC_CONSTRAINTS_COMPATIBLE ||
        generic_method_constraints_relation(numeric, integer) != GENERIC_CONSTRAINTS_INCOMPATIBLE ||
        generic_method_constraints_relation(object, child) != GENERIC_CONSTRAINTS_UNKNOWN ||
        generic_method_constraints_relation(dependent, wider) != GENERIC_CONSTRAINTS_COMPATIBLE ||
        generic_method_constraints_relation(dependent, reader) != GENERIC_CONSTRAINTS_COMPATIBLE)
        fail("generic contract probe mismatch");
    emit_program(build);
}
#endif
#else
#ifdef MEO_SOCKET_PROBE
static void meo_probe_socket_shutdown(void);
#endif
#if defined(MEO_CAPACITY_PROBE) || defined(ASYNC_OPERATION_PROBE) || defined(ASYNC_BACKEND_PROBE) || defined(MEO_SOCKET_PROBE) || defined(MEO_CALLBACK_PROBE)
#define MEO_ASYNC_OPERATIONS 1
#endif
#ifdef MEO_FILE_POOL_PROBE
static void meo_file_probe_before_read(void);
#endif
/* Fail only native pool startup. Scheduler threads must still run. */
#ifdef MEO_RELIEF_PROBE
static int fail_worker_start(void);
#elif defined(MEO_WORKER_ERROR_PROBE)
#ifdef MEO_WORKER_RETRY_PROBE
/* The pool holds its scheduler lock. Allow a real retry in this process. */
static int fail_worker_start(void) {
    static int attempts;
    return attempts++ == 0;
}
#else
#define fail_worker_start() 1
#endif
#endif
#if defined(MEO_WORKER_ERROR_PROBE) || defined(MEO_RELIEF_PROBE)
#ifdef _WIN32
#define CreateThread(a,b,fn,d,e,f) (!strcmp(#fn, "meo_io_worker") && fail_worker_start() ? \
    (SetLastError(0x12345678), (HANDLE)NULL) : CreateThread(a,b,fn,d,e,f))
#else
#include <pthread.h>
#define pthread_create(a,b,fn,d) (!strcmp(#fn, "meo_io_worker") && fail_worker_start() ? \
    0x12345678 : pthread_create(a,b,fn,d))
#endif
#endif
#ifdef MEO_PROBE_ALLOCATOR_ORIGIN
/* Preserve the original allocator and synchronization. The optional
   observer sees the caller, not the address of a temporary expression. */
#undef malloc
#undef calloc
#define malloc(n) (MEO_PROBE_ALLOCATOR_ORIGIN(__func__, #n), locked_malloc(n))
#define calloc(n, s) (MEO_PROBE_ALLOCATOR_ORIGIN(__func__, #s), locked_calloc(n, s))
#endif
#ifdef MEO_TEST_INTERRUPT
#include "../../../interop/author/bind/hooks.h"
#endif
#ifdef MEO_TEST_CHECKPOINTS
#include "../../../stdlib/packages/installed_packages/checkpoints.h"
#endif
#ifdef MEO_HTTP_FAULT_TEST
void phase24Arm(int64_t site) {
    const char *selected = getenv("MEO_HTTP_FAULT");
    if (selected && strtol(selected, NULL, 10) == site) {
        fprintf(stderr, "deny at site %d\n", (int)site);
        fail_at = attempts + 1;
    }
}
#endif
#ifdef MEO_CLEANUP_MARKERS
void probeNumber(int64_t n) { printf("%lld\n", (long long)n); }

/* Keep observations independent of the failing Meo allocator. */
void probeTrue(void) { puts("true"); }
void probeFalse(void) { puts("false"); }
void probeCaught(void) { puts("caught"); }
void probeDone(void) { puts("done"); }
void probeStorage(void) { puts("storage"); }
void probeCleanup(void) { puts("cleanup"); }
void probeRecovered(void) { puts("recovered"); }
void probeText(void) { puts("text"); }
void probeFirst(void) { puts("first"); }
void probeSecond(void) { puts("second"); }
void probeWorkerCleanup(void) { puts("worker cleanup"); }

#endif
#define main sample_main
#include "program.c"
#undef main
#ifdef MEO_REST_RESIZE_PROBE
/* The isolate heap adds its charge before forwarding the first 4-to-8 KiB
   response buffer growth to the allocator. Only fail with a live session. */
static int deny_download_growth(size_t count, size_t size) {
    return count == 1 && size == 8192 + sizeof(MeoCharge) && tlsActive &&
           getenv("MEO_DENY_DOWNLOAD");
}
#endif
#ifdef MEO_OOM_LIBRARY
static int sample_main(void) {
    MeoLibraryContext *context = NULL;
    int64_t result = 123;
    if (meo_p6_rescue_context_create(&context)) return 1;
    /* The export first allocates its call state, then the managed Item. */
    fail_at = attempts + 2;
    if (meo_p6_rescue_recover(context, &result) || result != 42) return 2;
    if (meo_p6_rescue_recover(context, &result) || result != 7) return 3;
    fail_at = attempts + 2;
    if (meo_p6_rescue_propagate(context, &result) != MEO_LIBRARY_FATAL || result != 7) return 4;
    if (meo_p6_rescue_recover(context, &result) != MEO_LIBRARY_FAILED || result != 7) return 5;
    return meo_p6_rescue_context_destroy(context);
}
#endif
#ifdef MEO_PENDING_RETURN_LIBRARY
static int sample_main(void) {
    MeoLibraryContext *context = NULL;
    unsigned char sentinel = 0;
    MeoLibraryBuffer output = {&sentinel, 123};
    if (meo_p7_pending_context_create(&context)) return 1;
    if (meo_p7_pending_read_message(context, &output) != MEO_LIBRARY_FATAL) return 2;
    if (meo_p7_pending_read_message(context, &output) != MEO_LIBRARY_FAILED) return 3;
    if (output.data != &sentinel || output.length != 123) return 4;
    if (meo_p7_pending_context_destroy(context)) return 5;
    return 0;
}
#endif
#ifdef MEO_CALLBACK_PROBE
#include "../../../interop/events/providers/retained_callback_probe.h"
#endif
#ifdef MEO_SOCKET_PROBE
#include "../../../stdlib/network/providers/async_socket_probe.h"
#endif
#ifdef MEO_CAPACITY_PROBE
/* Keep cancelled requests charged until the peer has used the remainder. */
static uint64_t held[3];
static uint64_t capacity_take(size_t bytes) {
    MeoIoOperation *op;
    MeoIoResult status = meo_io_admit(&meo_io_native, bytes, NULL, &op);
    if (status == MEO_IO_NOMEM) meo_out_of_memory("MEO operation allocation failed\n");
    if (status != MEO_IO_ACCEPTED) abort();
    uint64_t id = op->id;
    meo_io_cancel(&id);
    return id;
}
void capacity_hold(void) {
    MeoIoOperation *op;
    held[0] = capacity_take(6);
    if (meo_io_admit(&meo_io_native, 1, NULL, &op) != MEO_IO_BUSY || op) abort();
    held[1] = capacity_take(0);
    held[2] = capacity_take(0);
    if (meo_io_admit(&meo_io_native, 0, NULL, &op) != MEO_IO_BUSY || op) abort();
}
void capacity_peer(void) {
    uint64_t id = capacity_take(2);
    if (meo_io_requests != 4 || meo_io_buffer_bytes != 8 ||
        meo_io_finish(id, 0, 0) != MEO_IO_DISCARDED) abort();
}
void capacity_release(void) {
    for (size_t i = 0; i < 3; ++i) {
        if (held[i] && meo_io_finish(held[i], 0, 0) != MEO_IO_DISCARDED) abort();
        held[i] = 0;
    }
    if (meo_io_requests || meo_io_buffer_bytes) abort();
}
#endif
#ifdef MEO_RELIEF_PROBE
static int gated, released, denied;
/* Called under the scheduler lock. Let the original workers drain the
   accepted queue after simulating failure to create the reserve. */
static int fail_worker_start(void) {
    if (meo_library_backend.pool.started != 2 || !getenv("MEO_DENY_RELIEF")) return 0;
    if (denied || gated != 2 || !meo_library_backend.pool.head) abort();
    denied = released = 1;
    meo_signal();
    return 1;
}
int64_t relief_step(uint8_t *data, int64_t size) {
    if (size != 1) abort();
    meo_lock();
    MeoIoPool *pool = &meo_library_backend.pool;
    if (*data <= 2) {
        ++gated;
        meo_signal();
        while (!released && !meo_closing) meo_wait();
    } else {
        if (denied != !!getenv("MEO_DENY_RELIEF")) abort();
        if (gated != 2 || pool->started != (denied ? 2 : 3) || pool->relief_at) abort();
        if (*data == 3 && !denied) {
            if (released || meo_library_backend.pending != 3) abort();
            released = 1;
            meo_signal();
        }
    }
    meo_unlock();
    *data += 10;
    return 1;
}
void relief_wait(void) {
    ledger_lock();
    int failed = fail_at && attempts >= fail_at;
    ledger_unlock();
    if (failed) meo_out_of_memory("MEO operation allocation failed\n");
    meo_lock();
    while (gated < 2) meo_wait();
    if (meo_library_backend.pool.started != 2) abort();
    meo_unlock();
}
#endif
#ifdef MEO_FILE_POOL_PROBE
static int file_started, file_released;
static void meo_file_probe_before_read(void) {
    meo_lock();
    ++file_started;
    meo_signal();
    while (!meo_closing && ((!file_released && file_started == 1) || file_started == 5))
        meo_wait();
    meo_unlock();
}
void meo_probe_file_started(void) {
    /* After yield a failed child may never reach the worker barrier. */
    ledger_lock();
    int failed = fail_at && attempts >= fail_at;
    ledger_unlock();
    if (failed) meo_out_of_memory("MEO operation allocation failed\n");
    meo_lock();
    while (file_started < (file_released ? 5 : 1)) meo_wait();
    meo_unlock();
}
void meo_probe_file_release(void) {
    meo_lock();
    file_released = 1;
    meo_signal();
    meo_unlock();
}
#endif
#ifdef ASYNC_BACKEND_PROBE
#include "../../../concurrency/tasks/providers/async_backend_probe.h"
#endif
#ifdef ASYNC_OPERATION_PROBE
#include "../../../concurrency/tasks/providers/async_operation_probe.h"
#endif
#ifdef STACK_GROWTH_PROBE
int64_t meo_probe_stack_charge(void) {
    if (meo_process_charge_kib != meo_active_runtime->stack_charge_kib)
        abort();
    return (int64_t)meo_process_charge_kib;
}
#endif
#ifdef ISOLATE_OVERLAP
static unsigned arrived;
static MEO_RUNTIME_THREAD_LOCAL int64_t worker_marker;
void meo_probe_arrive(int64_t marker) {
    worker_marker = marker;
    meo_lock();
    ++arrived;
    meo_signal();
    while (arrived != 2) meo_wait();
    meo_unlock();
}
int64_t meo_probe_marker(void) { return worker_marker; }
#endif
#ifdef ISOLATE_SHUTDOWN
static int started;
void meo_probe_block(void) {
    meo_lock();
    started = 1;
    meo_signal();
    while (!meo_isolate_stopping()) meo_wait();
    meo_unlock();
#ifdef _WIN32
    Sleep(100);
#else
    struct timespec delay = {0, 100000000};
    nanosleep(&delay, NULL);
#endif
}
void meo_probe_started(void) {
    meo_lock();
    while (!started) meo_wait();
    meo_unlock();
}
#endif
#ifdef MEO_EXAMPLE_NATIVE_PROBE
#include "api.c"
#endif
#endif
#undef free
#undef calloc
#undef malloc
#undef realloc
#endif

#ifdef ALLOCATION_PROBE_SELF_TEST
int main(int argc, char **argv) {
    if (atexit(check_cleanup))
        return 99;
    void *pointer = probe_malloc(7);
    if (!pointer)
        return 100;
    if (argc > 1)
        return 0;
    probe_free(pointer);
    return 0;
}
#else

#ifdef COLLECTION_CLEANUP_PROBE
static size_t collection_checkpoints;
static const struct {
    const char *phase;
    size_t expected_live;
} collection_cleanup_checks[] = {
    {"List removeAt", 4}, /* Collection, buffer, and one string per surviving element. */
    {"List clear", 1},
    {"Map remove", 8}, /* Collection, table, entry, key and value per survivor. */
    {"Map clear", 1},
    {"Set remove", 6}, /* Collection, table, and an entry plus a string per survivor. */
    {"Set clear", 1},
};

static void check_collection_cleanup_checkpoint(size_t count, size_t size) {
    if (count != 1 || size != sizeof(MeoAllocation) + meo_class_436c65616e7570436865636b706f696e74_type.size)
        return;
    if (collection_checkpoints >= sizeof(collection_cleanup_checks) / sizeof(collection_cleanup_checks[0])) {
        fputs("unexpected collection cleanup checkpoint\n", stderr);
        probe_exit(95);
    }
    if (live_count != collection_cleanup_checks[collection_checkpoints].expected_live) {
        fprintf(stderr, "%s left %zu live allocations, expected %zu\n",
                collection_cleanup_checks[collection_checkpoints].phase, live_count,
                collection_cleanup_checks[collection_checkpoints].expected_live);
        probe_exit(95);
    }
    ++collection_checkpoints;
}
#endif

#ifdef EMBEDDED_PROBE
#include "../../../language/ownership/providers/embedded_probe.h"
#endif
#ifdef MAP_PROBE
#include "../../../language/collections/providers/map_probe.h"
#endif
#ifdef WEAK_SET_PROBE
#include "../../../language/ownership/providers/weak_set_probe.h"
#endif
#ifdef EMBEDDED_SET_ALGEBRA_PROBE
#include "../../../language/ownership/providers/embedded_set_algebra_probe.h"
#endif
#ifdef WEAK_KEY_MAP_PROBE
#include "../../../language/ownership/providers/weak_key_map_probe.h"
#endif
#ifdef DUAL_WEAK_PROBE
#include "../../../language/ownership/providers/dual_weak_probe.h"
#endif
#ifdef COMPILER_PROBE
#include "compiler_cleanup_probe.h"
#endif
#ifdef MANAGED_STRUCT_PROBE
#include "../../../language/records/providers/managed_struct_probe.h"
#endif
#ifdef COLLECTION_REPLACEMENT_PROBE
#include "../../../language/collections/providers/collection_replacement_probe.h"
#endif

#ifdef MEO_TLS_AUDIT
static void check_tls_cleanup(void) {
    fprintf(stderr, "TLS owners %u peak %u released %u active %u\n", tlsAcquired, tlsPeak, tlsReleased, tlsActive);
    fprintf(stderr, "TLS connections %u/%u operations %u/%u borrowed bytes %llu/%llu\n",
            tlsOpened, tlsClosed, tlsStarted, tlsFinished, tlsBorrowed, tlsReturned);
    fprintf(stderr, "TLS provider references %u/%u\n", tlsProviderRefs, tlsProviderDrops);
    if (tlsProviderRefs != tlsProviderDrops || tlsActive || tlsAcquired != tlsReleased || tlsOpened != tlsClosed ||
        tlsStarted != tlsFinished || tlsBorrowed != tlsReturned) abort();
}
#endif

static void configure_allocation_probe(int argc, char **argv) {
    if (argc > 1)
        fail_at = (unsigned)strtoul(argv[1], NULL, 10);
    fail_continuously = argc > 2 && !strcmp(argv[2], "repeat");
#ifdef MEO_COUNT_ATTEMPTS
    report_attempts = argc > 1 && !strcmp(argv[1], "count");
#endif
}

#ifndef MEO_ALLOCATION_PROBE_ENTRY
#define MEO_ALLOCATION_PROBE_ENTRY main
#endif
int MEO_ALLOCATION_PROBE_ENTRY(int argc, char **argv) {
#ifdef ASAN_RUN
    if (setvbuf(stdout, NULL, _IONBF, 0))
        return 101;
#endif
#ifdef MEO_AUTHOR_PROBE
    char *settings[] = {argv[0], getenv("MEO_DENY"), getenv("MEO_REPEAT")};
    if (!settings[1]) settings[1] = "count";
    configure_allocation_probe(settings[2] ? 3 : 2, settings);
#else
    configure_allocation_probe(argc, argv);
#endif
#ifdef MEO_TLS_AUDIT
    if (atexit(check_tls_cleanup)) return 99;
#endif
    if (atexit(check_cleanup))
        return 99;
#ifdef EMBEDDED_PROBE
    return probe_embedded_list();
#elif defined(MAP_PROBE)
    return probe_value_map();
#elif defined(WEAK_SET_PROBE)
    return probe_weak_set();
#elif defined(EMBEDDED_SET_ALGEBRA_PROBE)
    return probe_embedded_set_algebra();
#elif defined(WEAK_KEY_MAP_PROBE)
    return probe_weak_key_map();
#elif defined(DUAL_WEAK_PROBE)
    return probe_dual_weak_map();
#elif defined(COMPILER_PROBE)
    return probe_compiler(argc, argv);
#elif defined(MANAGED_STRUCT_PROBE)
    return probe_managed_struct_copy();
#else
#if defined(PROCESS_ARGUMENT_PROBE) && defined(MEO_PROCESS_ARGV)
    int status = sample_main(argc, argv);
#else
    int status = sample_main();
#endif
#ifdef MEO_CHECK_NO_ALLOCATIONS
    if (attempts) return 96;
#endif
#ifdef MEO_CALLBACK_PROBE
    meo_probe_callback_join(status);
#endif
#ifdef ASYNC_BACKEND_PROBE
    if (meo_io_backends || meo_io_pending || meo_io_heap.bytes || meo_io_waits) abort();
    if (!status && (backend_drained != 3 || backend_stopped != 3 || late_ack != 1)) abort();
#endif
#ifdef ASYNC_OPERATION_PROBE
    io_check_empty();
    if (getenv("MEO_PROBE_BUSY_MOVE") && (io_released[0] != 1 || io_released[1] != 1)) abort();
    if (!status) {
        if (!io_drained || io_released[2] != 1 || io_released[4] != 1)
            abort();
        puts("native cleanup");
    }
#endif
#ifdef UTF8_STREAM_BOUND_PROBE
    if (!status && peak_live_bytes > 2048) {
        fprintf(stderr, "streaming UTF-8 exceeded bounded memory: %zu bytes\n", peak_live_bytes);
        return 95;
    }
#endif
#ifdef COLLECTION_REPLACEMENT_PROBE
    if (!status && replacement_phase != 4) {
        fputs("missing collection replacement checkpoint\n", stderr);
        return 95;
    }
#endif
#ifdef COLLECTION_CLEANUP_PROBE
    if (!status && collection_checkpoints != sizeof(collection_cleanup_checks) / sizeof(collection_cleanup_checks[0])) {
        fputs("missing collection cleanup checkpoint\n", stderr);
        return 95;
    }
#endif
#ifdef EXPECT_EMPTY_BEFORE_CALLOC_AFTER
    if (!status && (!scope_checkpoint_seen || attempts != EXPECT_EMPTY_BEFORE_CALLOC_AFTER + 1)) {
        fputs("expected the scope cleanup checkpoint at the final allocation\n", stderr);
        return 95;
    }
#endif
#ifdef EXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER
    if (!status && attempts != EXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER + 1) {
        fputs("unexpected allocation count during weak block cleanup check\n", stderr);
        return 95;
    }
#endif
    return status;
#endif
}
#endif
