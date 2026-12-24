#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#if (defined(VO4_SOCKET_PROBE) || defined(VO4_TCP_PROBE)) && defined(_WIN32)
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

#ifdef COMPILER_PROBE
/* A source-only project may load all six embedded providers together. */
static void *live[32768];
#else
static void *live[2048];
#endif
static size_t live_sizes[sizeof(live) / sizeof(live[0])];
static size_t live_count;
static size_t live_bytes;
static size_t peak_live_bytes;
static size_t total_allocations;
static size_t total_frees;
static unsigned attempts;
static unsigned fail_at;
static int fail_continuously;
#ifdef VO4_COUNT_ATTEMPTS
static int report_attempts;
#endif

static int fail_allocation(void) {
    ++attempts;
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
    live[live_count] = pointer;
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

static void *probe_calloc(size_t count, size_t size) {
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
    for (size_t i = live_count; i-- > 0;) {
        if (live[i] == pointer) {
            if (live_bytes < live_sizes[i]) {
                fputs("allocation accounting underflow\n", stderr);
                probe_exit(97);
            }
            live_bytes -= live_sizes[i];
            --live_count;
            live[i] = live[live_count];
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
#ifdef VO4_REPORT_LIVE_BYTES
    fprintf(stderr, "peak %zu final %zu\n", peak_live_bytes, live_bytes);
#endif
#ifdef VO4_COUNT_ATTEMPTS
    if (report_attempts) fprintf(stderr, "allocation attempts %u\n", attempts);
#endif
#ifdef VO4_CHECK_LAST_ALLOCATION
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
void emit_program(Vo4SourceBuild *build);

void probe_emit_program(Vo4SourceBuild *build) {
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
#ifdef VO4_SOCKET_PROBE
static void vo_probe_socket_shutdown(void);
#endif
#if defined(VO4_CAPACITY_PROBE) || defined(ASYNC_OPERATION_PROBE) || defined(ASYNC_BACKEND_PROBE) || defined(VO4_SOCKET_PROBE) || defined(VO4_CALLBACK_PROBE)
#define VO4_ASYNC_OPERATIONS 1
#endif
#ifdef VO4_FILE_POOL_PROBE
static void vo_file_probe_before_read(void);
#endif
/* Fail only native pool startup. Scheduler threads must still run. */
#ifdef VO4_RELIEF_PROBE
static int fail_worker_start(void);
#elif defined(VO4_WORKER_ERROR_PROBE)
#define fail_worker_start() 1
#endif
#if defined(VO4_WORKER_ERROR_PROBE) || defined(VO4_RELIEF_PROBE)
#ifdef _WIN32
#define CreateThread(a,b,fn,d,e,f) (!strcmp(#fn, "vo_io_worker") && fail_worker_start() ? \
    (SetLastError(0x12345678), (HANDLE)NULL) : CreateThread(a,b,fn,d,e,f))
#else
#include <pthread.h>
#define pthread_create(a,b,fn,d) (!strcmp(#fn, "vo_io_worker") && fail_worker_start() ? \
    0x12345678 : pthread_create(a,b,fn,d))
#endif
#endif
#define main sample_main
#include "program.c"
#undef main
#ifdef VO4_OOM_LIBRARY
static int sample_main(void) {
    VoLibraryContext *context = NULL;
    int64_t result = 123;
    if (vo4_p6_rescue_context_create(&context)) return 1;
    /* The export first allocates its call state, then the managed Item. */
    fail_at = attempts + 2;
    if (vo4_p6_rescue_recover(context, &result) || result != 42) return 2;
    if (vo4_p6_rescue_recover(context, &result) || result != 7) return 3;
    fail_at = attempts + 2;
    if (vo4_p6_rescue_propagate(context, &result) != VO4_LIBRARY_FATAL || result != 7) return 4;
    if (vo4_p6_rescue_recover(context, &result) != VO4_LIBRARY_FAILED || result != 7) return 5;
    return vo4_p6_rescue_context_destroy(context);
}
#endif
#ifdef VO4_PENDING_RETURN_LIBRARY
static int sample_main(void) {
    VoLibraryContext *context = NULL;
    unsigned char sentinel = 0;
    VoLibraryBuffer output = {&sentinel, 123};
    if (vo4_p7_pending_context_create(&context)) return 1;
    if (vo4_p7_pending_read_message(context, &output) != VO4_LIBRARY_FATAL) return 2;
    if (vo4_p7_pending_read_message(context, &output) != VO4_LIBRARY_FAILED) return 3;
    if (output.data != &sentinel || output.length != 123) return 4;
    if (vo4_p7_pending_context_destroy(context)) return 5;
    return 0;
}
#endif
#ifdef VO4_CALLBACK_PROBE
#include "retained_callback_probe.h"
#endif
#ifdef VO4_SOCKET_PROBE
#include "async_socket_probe.h"
#endif
#ifdef VO4_CAPACITY_PROBE
/* Keep cancelled requests charged until the peer has used the remainder. */
static uint64_t held[3];
static uint64_t capacity_take(size_t bytes) {
    VoIoOperation *op;
    VoIoResult status = vo_io_admit(&vo_io_native, bytes, NULL, &op);
    if (status == VO_IO_NOMEM) vo_out_of_memory("VO4 operation allocation failed\n");
    if (status != VO_IO_ACCEPTED) abort();
    uint64_t id = op->id;
    vo_io_cancel(&id);
    return id;
}
void capacity_hold(void) {
    VoIoOperation *op;
    held[0] = capacity_take(6);
    if (vo_io_admit(&vo_io_native, 1, NULL, &op) != VO_IO_BUSY || op) abort();
    held[1] = capacity_take(0);
    held[2] = capacity_take(0);
    if (vo_io_admit(&vo_io_native, 0, NULL, &op) != VO_IO_BUSY || op) abort();
}
void capacity_peer(void) {
    uint64_t id = capacity_take(2);
    if (vo_io_requests != 4 || vo_io_buffer_bytes != 8 ||
        vo_io_finish(id, 0, 0) != VO_IO_DISCARDED) abort();
}
void capacity_release(void) {
    for (size_t i = 0; i < 3; ++i) {
        if (held[i] && vo_io_finish(held[i], 0, 0) != VO_IO_DISCARDED) abort();
        held[i] = 0;
    }
    if (vo_io_requests || vo_io_buffer_bytes) abort();
}
#endif
#ifdef VO4_RELIEF_PROBE
static int gated, released, denied;
/* Called under the scheduler lock. Let the original workers drain the
   accepted queue after simulating failure to create the reserve. */
static int fail_worker_start(void) {
    if (vo_library_backend.pool.started != 2 || !getenv("VO4_DENY_RELIEF")) return 0;
    if (denied || gated != 2 || !vo_library_backend.pool.head) abort();
    denied = released = 1;
    vo_signal();
    return 1;
}
int64_t relief_step(uint8_t *data, int64_t size) {
    if (size != 1) abort();
    vo_lock();
    VoIoPool *pool = &vo_library_backend.pool;
    if (*data <= 2) {
        ++gated;
        vo_signal();
        while (!released && !vo_closing) vo_wait();
    } else {
        if (denied != !!getenv("VO4_DENY_RELIEF")) abort();
        if (gated != 2 || pool->started != (denied ? 2 : 3) || pool->relief_at) abort();
        if (*data == 3 && !denied) {
            if (released || vo_library_backend.pending != 3) abort();
            released = 1;
            vo_signal();
        }
    }
    vo_unlock();
    *data += 10;
    return 1;
}
void relief_wait(void) {
    ledger_lock();
    int failed = fail_at && attempts >= fail_at;
    ledger_unlock();
    if (failed) vo_out_of_memory("VO4 operation allocation failed\n");
    vo_lock();
    while (gated < 2) vo_wait();
    if (vo_library_backend.pool.started != 2) abort();
    vo_unlock();
}
#endif
#ifdef VO4_FILE_POOL_PROBE
static int file_started, file_released;
static void vo_file_probe_before_read(void) {
    vo_lock();
    ++file_started;
    vo_signal();
    while (!vo_closing && ((!file_released && file_started == 1) || file_started == 5))
        vo_wait();
    vo_unlock();
}
void vo_probe_file_started(void) {
    /* After yield a failed child may never reach the worker barrier. */
    ledger_lock();
    int failed = fail_at && attempts >= fail_at;
    ledger_unlock();
    if (failed) vo_out_of_memory("VO4 operation allocation failed\n");
    vo_lock();
    while (file_started < (file_released ? 5 : 1)) vo_wait();
    vo_unlock();
}
void vo_probe_file_release(void) {
    vo_lock();
    file_released = 1;
    vo_signal();
    vo_unlock();
}
#endif
#ifdef ASYNC_BACKEND_PROBE
#include "async_backend_probe.h"
#endif
#ifdef ASYNC_OPERATION_PROBE
#include "async_operation_probe.h"
#endif
#ifdef STACK_GROWTH_PROBE
int64_t vo_probe_stack_charge(void) {
    if (vo_process_charge_kib != vo_active_runtime->stack_charge_kib)
        abort();
    return (int64_t)vo_process_charge_kib;
}
#endif
#ifdef ISOLATE_OVERLAP
static unsigned arrived;
static VO4_RUNTIME_THREAD_LOCAL int64_t worker_marker;
void vo_probe_arrive(int64_t marker) {
    worker_marker = marker;
    vo_lock();
    ++arrived;
    vo_signal();
    while (arrived != 2) vo_wait();
    vo_unlock();
}
int64_t vo_probe_marker(void) { return worker_marker; }
#endif
#ifdef ISOLATE_SHUTDOWN
static int started;
void vo_probe_block(void) {
    vo_lock();
    started = 1;
    vo_signal();
    while (!vo_isolate_stopping()) vo_wait();
    vo_unlock();
#ifdef _WIN32
    Sleep(100);
#else
    struct timespec delay = {0, 100000000};
    nanosleep(&delay, NULL);
#endif
}
void vo_probe_started(void) {
    vo_lock();
    while (!started) vo_wait();
    vo_unlock();
}
#endif
#ifdef VO4_EXAMPLE_NATIVE_PROBE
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
    {"List removeAt", 6}, /* Collection, buffer, and two strings per surviving element. */
    {"List clear", 1},
    {"Map remove", 12}, /* Collection, table, and an entry plus four strings per survivor. */
    {"Map clear", 1},
    {"Set remove", 8}, /* Collection, table, and an entry plus two strings per survivor. */
    {"Set clear", 1},
};

static void check_collection_cleanup_checkpoint(size_t count, size_t size) {
    if (count != 1 || size != sizeof(VoAllocation) + vo_class_436c65616e7570436865636b706f696e74_type.size)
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
#include "embedded_probe.h"
#endif
#ifdef MAP_PROBE
#include "map_probe.h"
#endif
#ifdef WEAK_SET_PROBE
#include "weak_set_probe.h"
#endif
#ifdef EMBEDDED_SET_ALGEBRA_PROBE
#include "embedded_set_algebra_probe.h"
#endif
#ifdef WEAK_KEY_MAP_PROBE
#include "weak_key_map_probe.h"
#endif
#ifdef DUAL_WEAK_PROBE
#include "dual_weak_probe.h"
#endif
#ifdef COMPILER_PROBE
#include "compiler_cleanup_probe.h"
#endif
#ifdef MANAGED_STRUCT_PROBE
#include "managed_struct_probe.h"
#endif
#ifdef COLLECTION_REPLACEMENT_PROBE
#include "collection_replacement_probe.h"
#endif

static void configure_allocation_probe(int argc, char **argv) {
    if (argc > 1)
        fail_at = (unsigned)strtoul(argv[1], NULL, 10);
    fail_continuously = argc > 2 && !strcmp(argv[2], "repeat");
#ifdef VO4_COUNT_ATTEMPTS
    report_attempts = argc > 1 && !strcmp(argv[1], "count");
#endif
}

#ifndef VO4_ALLOCATION_PROBE_ENTRY
#define VO4_ALLOCATION_PROBE_ENTRY main
#endif
int VO4_ALLOCATION_PROBE_ENTRY(int argc, char **argv) {
#ifdef ASAN_RUN
    if (setvbuf(stdout, NULL, _IONBF, 0))
        return 101;
#endif
    configure_allocation_probe(argc, argv);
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
#if defined(PROCESS_ARGUMENT_PROBE) && defined(VO4_PROCESS_ARGV)
    int status = sample_main(argc, argv);
#else
    int status = sample_main();
#endif
#ifdef VO4_CHECK_NO_ALLOCATIONS
    if (attempts) return 96;
#endif
#ifdef VO4_CALLBACK_PROBE
    vo_probe_callback_join(status);
#endif
#ifdef ASYNC_BACKEND_PROBE
    if (vo_io_backends || vo_io_pending || vo_io_heap.bytes || vo_io_waits) abort();
    if (!status && (backend_drained != 3 || backend_stopped != 3 || late_ack != 1)) abort();
#endif
#ifdef ASYNC_OPERATION_PROBE
    io_check_empty();
    if (getenv("VO4_PROBE_BUSY_MOVE") && (io_released[0] != 1 || io_released[1] != 1)) abort();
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
