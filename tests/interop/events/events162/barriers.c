/* Pause A inside its actual runtime post, after claiming the writer.
   B must remain usable through A's withdrawal and the final shutdown. */
static void entering(void *);
static void draining(void);
#define MEO_TEST_CALLBACK_POST(context) entering(context)
#define MEO_TEST_CALLBACK_DRAIN() draining()
#define MEO_ALLOCATION_PROBE_ENTRY run_checked
#include "../../../memory/allocations/providers/allocation_probe.c"
#define calloc locked_calloc
#define free locked_free
#include "bindings.c"
#undef calloc
#undef free
#define command provider_command
#include <provider.c>
#undef command

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "barrier line %d: %s\n", \
    __LINE__, #expr); abort(); } } while (0)

static MeoThread producer;
static void *paused_context;
static unsigned entered, draining_now, returned;

static void wait_locked(const unsigned *signal) {
    uint64_t limit = meo_deadline_after(10000);
    while (!*signal) {
        CHECK(meo_millis() < limit);
        meo_io_sleep_locked(limit);
    }
}

static void entering(void *context) {
    if (context != paused_context) return;
    meo_lock();
    CHECK(!entered && !draining_now);
    ++entered;
    meo_signal();
    wait_locked(&draining_now);
    meo_unlock();
}

static void draining(void) {
    CHECK(entered && !returned && meo_closing && !draining_now);
    CHECK(stopped[0] == 1 && stopped[1] == 1 && !acknowledged[0] && acknowledged[1] == 1);
    CHECK(meo_callback_live == 1 && meo_io_requests == 1 && meo_io_buffer_bytes == MEO_CALLBACK_CHARGE);
    meo_events_listen_events_channel *ch = streams[0].context;
    MeoCallbackRegistration *r = ch->context;
    CHECK(atomic_load(&ch->refs) == 1 && atomic_load(&ch->closed) && atomic_load(&ch->writing));
    CHECK(!r->waiter && !r->count && r->closed);
    CHECK(!meo_events_listen_events_records[0].current && !meo_events_listen_events_records[1].current);
    CHECK(atomic_load(&meo_events_listen_events_records[0].reserved) == sizeof *ch &&
          !atomic_load(&meo_events_listen_events_records[1].reserved));
    ++draining_now;
    meo_signal();
}

#ifdef _WIN32
static DWORD WINAPI post_on_worker(void *unused) {
#else
static void *post_on_worker(void *unused) {
#endif
    meo_events_listen_events_channel *ch = streams[0].context;
    CHECK(!meo_events_listen_events_claim());
    CHECK(meo_events_listen_events_pending(ch->session) == -1);
    CHECK(meo_events_listen_events_overflow(ch->session) == -1);
    CHECK(!meo_events_listen_events_start(ch->post, ch->context, ch->done));
    meo_events_listen_events_stop(ch);
    send_event(&streams[0], 2);
    CHECK(draining_now && !atomic_load(&ch->writing) && atomic_load(&ch->count) == 1);
    ++returned;
    acknowledge(&streams[0]);
    return 0;
}

int command(int n) {
    if (n != -20) return provider_command(n);
    meo_events_listen_events_channel *ch = streams[0].context;
    paused_context = ch->context;
    streams[0].delayed = 1;
    meo_lock();
#ifdef _WIN32
    producer = CreateThread(NULL, 0, post_on_worker, NULL, 0, NULL);
    CHECK(producer);
#else
    CHECK(!pthread_create(&producer, NULL, post_on_worker, NULL));
#endif
    wait_locked(&entered);
    meo_unlock();
    return 0;
}

int main(int argc, char **argv) {
    CHECK(!run_checked(argc, argv));
#ifdef _WIN32
    CHECK(WaitForSingleObject(producer, 10000) == WAIT_OBJECT_0 && CloseHandle(producer));
#else
    CHECK(!pthread_join(producer, NULL));
#endif
    CHECK(returned == 1 && balance() == 2 && !atomic_load(&meo_events_listen_events_records[0].reserved));
    CHECK(!meo_callback_live && !meo_io_requests && !meo_io_buffer_bytes && !meo_io_heap.bytes);
    CHECK(!meo_io_waits && !meo_io_pending && !live_count && total_allocations == total_frees);
    fprintf(stderr, "workers 0 waiters 0 pending 0 starts 2 stops 2 acks 2\n");
    return 0;
}
