/* Single translation unit for the private feasibility experiment.
   Provider and SQLite never see Meo state. */
#define MEO_ALLOCATION_PROBE_ENTRY probe_entry
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

static int scenario, cancelled, guards, rejected, suppressed;
static uint64_t previous;

static void indirect_wait(void (*wait)(void)) { wait(); }

/* The pending target is real. The scoped handle is only used for this
   attempted await. No reference or waiter may be attached. */
static void await_ready(void) {
    MeoTaskHandle handle = {.task = meo_ready};
    MeoOwner guard;
    MeoTask *slot = NULL;
    meo_task_await(&handle.header, &guard, &slot, (MeoTraceEntry){0});
    abort();
}

static int64_t policy_call(int64_t x) {
    if (!meo_current->atomic_depth) abort();
    if (scenario == 3 && x == 6) indirect_wait(meo_task_yield);
    if (scenario == 4 && x == 2) indirect_wait(await_ready);
    /* Force the usual poll threshold during the generated helper calls. */
    meo_ticks = 256;
    int64_t answer = TEST_POLICY(x);
    if (meo_ticks != 256) abort();
    return answer;
}

static void expect_stop(Reply cb, uint64_t id) {
    int64_t output = 777;
    if (cb(id, 2, &output) != 1 || output != 777) abort();
}

#ifdef _WIN32
static DWORD WINAPI foreign(void *arg)
#else
static void *foreign(void *arg)
#endif
{
    expect_stop(meo_reply_enter, *(uint64_t *)arg);
    return 0;
}
static int64_t nested(int64_t x) {
    expect_stop(meo_reply_enter, meo_reply_current->ticket);
    return x;
}
static int64_t test_entry(int64_t mode, Reply cb, uint64_t id) {
    MeoReplyCall *call = meo_reply_current;
    if (!call || !id || previous == id) abort();
    if (previous) expect_stop(cb, previous);
    previous = id;
    switch (mode) {
    case 0: {
#ifdef _WIN32
        HANDLE h = CreateThread(NULL, 0, foreign, &id, 0, NULL);
        if (!h || WaitForSingleObject(h, 3000) != WAIT_OBJECT_0 || !CloseHandle(h)) abort();
#else
        pthread_t thread;
        if (pthread_create(&thread, NULL, foreign, &id) || pthread_join(thread, NULL)) abort();
#endif
        int64_t out = -1;
        if (cb(id, 3, &out) || out != 7) abort();
        return 1;
    }
    case 1: call->runtime = NULL; break;
    case 2: call->task = NULL; break;
    case 3: ++meo_finally_depth; break;
    case 4: call->owners = (MeoOwner *)(void *)call; break;
    case 5: break; /* The test handler attempts recursive entry. */
    case 6: if (cb(id, 2, NULL) != 1) abort(); break;
    default: abort();
    }
    expect_stop(cb, id);
    if (mode == 3) --meo_finally_depth;
    expect_stop(cb, id);
    ++rejected;
    return 1;
}

static int64_t checked_query(int64_t mode, Reply cb, uint64_t id) {
    if (mode == 3) {
        meo_active_runtime->running_coroutine->cancel_requested = 1;
        ++cancelled;
    }
    MeoTask *ready = meo_ready, *tail = meo_tail;
    if (mode == 0 && !ready) abort();
    size_t refs = ready ? ready->refs : 0;
    int64_t result = query(mode == 2 ? 6 : mode == 9 ? INT64_MAX : 2, cb, id);
    if (meo_ready != ready || meo_tail != tail || !settled() || meo_current->atomic_depth) abort();
    if (meo_current->waiting || (ready && (ready->first || ready->last || ready->refs != refs))) abort();
    if (result == -SQLITE_ABORT) {
        expect_stop(cb, id);
        ++suppressed;
    }
    return result;
}

int64_t exercise(int64_t mode) {
    if (mode == 1) {
        for (int i = 0; i <= 6; i++) {
            if (meo_reply_invoke(i, i == 5 ? nested : policy_call, test_entry) != 1) abort();
            expect_stop(meo_reply_enter, previous);
            ++guards;
        }
        return 1;
    }
    if (mode == 2 && scenario == 1) mode = 9;
    if (mode == 2 && scenario == 2) fail_at = attempts + 1;
    return meo_reply_invoke(mode, policy_call, checked_query);
}

static void balanced(void) {
    if (meo_reply_current || !settled() || sqlite3_shutdown() || sqlite3_memory_used() ||
        meo_ready || meo_tail || meo_default_runtime.coroutines ||
        live_count || total_allocations != total_frees) abort();
    fprintf(stderr, "db=%d stmt=%d drops=%d calls=%d stops=%d suppressed=%d "
            "guards=%d rejected=%d cancel=%d sqlite_live=0\n",
            closes, finalized, drops, calls, stops, suppressed, guards, rejected, cancelled);
}
int main(int argc, char **argv) {
    scenario = argc > 1 ? atoi(argv[1]) : 0;
    if (atexit(balanced)) return 91;
    return probe_entry(argc - 1, argv + 1);
}
