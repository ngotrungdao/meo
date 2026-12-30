/* Pause the generated provider inside the real runtime post. Shutdown,
   rather than elapsed time, orders the worker's final access. */
static void entering(void *);
static void draining(void);
#define MEO_TEST_CALLBACK_POST(context) entering(context)
#define MEO_TEST_CALLBACK_DRAIN() draining()
#define MEO_ALLOCATION_PROBE_ENTRY run_checked_program
#include "../../../memory/allocations/providers/allocation_probe.c"

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "event probe line %d: %s\n", \
    __LINE__, #test); abort(); } } while (0)

static unsigned deny, attempts_native, releases;
static void *reserve(size_t count, size_t size) {
    ++attempts_native;
    if (deny) { deny = 0; return NULL; }
    return locked_calloc(count, size);
}
static void retire(void *ptr) { ++releases; locked_free(ptr); }
#define calloc reserve
#define free retire
#include "bindings.c"
#undef free
#undef calloc

_Static_assert(MEO_CALLBACK_SLOTS == 4 && MEO_CALLBACK_BYTES == sizeof(int64_t),
               "unexpected runtime callback ABI");
struct Stream { Notify notify; void *user; void (*done)(void *); };
static struct Stream source;
static unsigned starts, stops, acks, entered, drained, returned, step;
static MeoThread worker;
static unsigned accepted, delivered;

static void wait_locked(const unsigned *flag) {
    uint64_t deadline = meo_deadline_after(10000);
    while (!*flag) {
        CHECK(meo_millis() < deadline);
        meo_io_sleep_locked(deadline);
    }
}

static void entering(void *context) {
    if (!accepted) return; /* first two admissions must succeed */
    meo_lock();
    CHECK(!entered && !drained && context);
    ++entered;
    meo_signal();
    wait_locked(&drained);
    meo_unlock();
}

static void retained_locked(void) {
    CHECK(entered && !returned && stops == 1 && !acks && releases == 1);
    CHECK(meo_callback_live == 1 && meo_io_requests == 1 && meo_io_buffer_bytes == MEO_CALLBACK_CHARGE);
    CHECK(meo_events_listen_events_current == NULL);
    meo_events_listen_events_channel *ch = source.user;
    MeoCallbackRegistration *registration = ch->context;
    CHECK(registration->closed && !registration->count && !registration->waiter);
    CHECK(atomic_load(&ch->refs) == 1 && atomic_load(&ch->writing));
}

static void draining(void) {
    CHECK(meo_closing && step == 7 && !drained);
    retained_locked();
    ++drained;
    meo_signal();
}

/* A real integer is queued, but the native producer has not yet returned.
   A caller already waiting on dispatchAsync can consume the prepared copy. */
static int paused_post(void *context, int64_t ticket) {
    CHECK(!meo_callback_post_int64(context, ticket));
    meo_lock();
    ++accepted;
    meo_signal();
    wait_locked(&delivered);
    meo_unlock();
    return 0;
}

#ifdef _WIN32
static DWORD WINAPI post_on_worker(void *ignored) {
#else
static void *post_on_worker(void *ignored) {
#endif
    meo_events_listen_events_channel *ch = source.user;
#ifdef EVENT_QUEUE_V2
    /* Do not publish until dispatch has actually installed its waiter. */
    MeoCallbackRegistration *reg = ch->context;
    meo_lock();
    uint64_t end = meo_deadline_after(10000);
    while (!reg->waiter) {
        CHECK(meo_millis() < end);
        meo_io_sleep_locked(meo_deadline_after(1));
    }
    meo_unlock();
#endif
    CHECK(meo_events_listen_events_pending() == -1);
    CHECK(meo_events_listen_events_overflow() == -1);
    CHECK(!meo_events_listen_events_start(ch->post, ch->context, ch->done));
    meo_events_listen_events_stop(ch);
    struct Notice n = {7, 2, 3, 30, "short-lived"};
    ch->post = paused_post;
    source.notify(source.user, &n);
    ch->post = meo_callback_post_int64;
#ifdef EVENT_QUEUE_V2
    CHECK(!atomic_load(&ch->count) && atomic_load(&ch->ready));
#else
    CHECK(atomic_load(&ch->published) == 1 && atomic_load(&ch->consumed) == 1);
#endif
    source.notify(source.user, &n);
    CHECK(drained && !atomic_load(&ch->writing));
#ifdef EVENT_QUEUE_V2
    CHECK(atomic_load(&ch->count) == 1 && atomic_load(&meo_events_listen_events_reserved) == sizeof *ch);
#else
    CHECK(atomic_load(&ch->published) == 1);
#endif
    ++returned;
    void (*done)(void *) = source.done;
    source = (struct Stream){0};
    ++acks;
    done(ch);
    return 0;
}

struct Stream *listen_events(Notify notify, void *user) {
    ++starts;
    CHECK(meo_events_listen_events_pending() == -1);
    meo_events_listen_events_channel *ch = user;
    CHECK(!meo_events_listen_events_start(ch->post, ch->context, ch->done));
    if (starts == 1) {
        struct Notice n = {7, 1, 5, 50, NULL};
        notify(user, &n);
#ifdef EVENT_QUEUE_V2
        CHECK(atomic_load(&ch->count) == 1);
#else
        CHECK(atomic_load(&ch->published) == 1);
#endif
        return NULL;
    }
    CHECK(starts == 2);
    source = (struct Stream){notify, user, NULL};
    return &source;
}

void detach_events(struct Stream *s, void (*done)(void *), void *user) {
    CHECK(s == &source && user == s->user && !stops && entered && !returned);
    CHECK(meo_events_listen_events_pending() == -1);
    ++stops;
    s->done = done; /* only the worker can acknowledge after its post returns */
}

int current_object(struct Stream *s, int slot, int generation) {
    CHECK(meo_events_listen_events_pending() == -1);
    return s == &source && slot == 7 && generation == 2;
}
int balance(void) { return 0; }

/* Simulate a competing writer while the winning post is still in flight. */
static void contend(void) {
    wait_locked(&accepted);
    struct Notice n = {7, 2, 4, 40, NULL};
    source.notify(source.user, &n);
    CHECK(meo_events_listen_events_overflow() == 2);
}

int command(int action) {
    CHECK(action == (int)step++);
    meo_lock();
    switch (action) {
    case 0:
        deny = 1;
        break;
    case 1:
        CHECK(!starts && !deny && !meo_callback_live && !meo_io_requests && !meo_io_buffer_bytes);
        break;
    case 2:
        CHECK(starts == 1 && releases == 1 && !meo_callback_live && !meo_io_requests && !meo_io_buffer_bytes);
        break;
    case 3: {
#ifdef _WIN32
        worker = CreateThread(NULL, 0, post_on_worker, NULL, 0, NULL);
        CHECK(worker);
#else
        CHECK(!pthread_create(&worker, NULL, post_on_worker, NULL));
#endif
#ifndef EVENT_QUEUE_V2
        contend();
#endif
        break;
    }
    case 4:
#ifdef EVENT_QUEUE_V2
        contend();
#endif
        CHECK(accepted && !delivered && !entered);
        break;
    case 5:
        ++delivered;
        meo_signal();
        wait_locked(&entered);
        break;
    case 6:
        retained_locked();
        CHECK(attempts_native == 3);
        break;
    default: abort();
    }
    meo_unlock();
    return 0;
}

int main(int argc, char **argv) {
    CHECK(!run_checked_program(argc, argv));
#ifdef _WIN32
    CHECK(WaitForSingleObject(worker, 10000) == WAIT_OBJECT_0 && CloseHandle(worker));
#else
    CHECK(!pthread_join(worker, NULL));
#endif
    CHECK(starts == 2 && stops == 1 && returned == 1 && acks == 1 && releases == 2);
    CHECK(drained && !source.user && !atomic_load(&meo_events_listen_events_reserved));
    CHECK(!meo_callback_live && !meo_io_requests && !meo_io_buffer_bytes && !meo_io_heap.bytes);
    CHECK(!live_count && !live_bytes && total_allocations == total_frees);
    fprintf(stderr, "channel %zu runtime %zu charge %zu\n", sizeof(meo_events_listen_events_channel),
            sizeof(MeoCallbackRegistration), (size_t)MEO_CALLBACK_CHARGE);
    puts("attempts=3 starts=2 stops=1 acks=1 released=2 workers=0 pending=0");
    return 0;
}
