/* Exercise the production int64 ABI. MEO_CALLBACK_PROBE would replace it
   with the internal byte-payload experiment. Both hooks run before admission
   or under the scheduler lock, never inside managed handler execution. */
static void entering_post(void *context);
static void draining_locked(void);
#define MEO_TEST_CALLBACK_POST(context) entering_post(context)
#define MEO_TEST_CALLBACK_DRAIN() draining_locked()
static int fail_reservation(void);
#define MEO_PROBE_FAIL_RESERVATION() fail_reservation()
#define MEO_ALLOCATION_PROBE_ENTRY run_checked_program
#include "../../../memory/allocations/providers/allocation_probe.c"

_Static_assert(MEO_CALLBACK_SLOTS == 4 && MEO_CALLBACK_BYTES == sizeof(int64_t),
               "expected the production integer queue");

#define REQUIRE(condition) do { if (!(condition)) { \
    fprintf(stderr, "retained callback probe line %d: %s\n", __LINE__, #condition); \
    abort(); \
} } while (0)

enum { REJECTED, BURST, CANCELLED, DELAYED, SHUTDOWN, N_PROVIDERS };
typedef struct {
    MeoCallbackInt64 post;
    MeoCallbackDone done;
    MeoCallbackRegistration *context;
    unsigned stops, acks;
} Provider;
static Provider providers[N_PROVIDERS];
static unsigned starts, admitted, full, closed, delivered, steps;
static unsigned entered, drained, returned;
static MeoThread worker;

/* The deadline only diagnoses a missing signal. Neither side uses time
   to select the ordering of close, post return or acknowledgement. */
static void wait_locked(const unsigned *flag) {
    uint64_t deadline = meo_deadline_after(10000);
    while (!*flag) {
        REQUIRE(meo_millis() < deadline);
        meo_io_sleep_locked(deadline);
    }
}

static void entering_post(void *context) {
    if (context != providers[DELAYED].context) return;
    meo_lock();
    REQUIRE(!entered && !drained);
    ++entered;
    meo_signal();
    wait_locked(&drained);
    meo_unlock();
}

static void check_charges_locked(size_t live_registrations) {
    REQUIRE(meo_callback_live == live_registrations);
    REQUIRE(meo_io_requests == live_registrations);
    REQUIRE(meo_io_buffer_bytes == live_registrations * MEO_CALLBACK_CHARGE);
}

static void check_retained_locked(int detached) {
    Provider *p = &providers[DELAYED];
    REQUIRE(entered == 1 && !returned && p->stops == 1 && !p->acks);
    MeoCallbackRegistration *r = p->context;
    REQUIRE(r && r->closed && !r->waiter && !r->count);
    REQUIRE(r->budget && r->budget->detached == detached);
    REQUIRE(r->budget->slots == 1 && r->budget->bytes == MEO_CALLBACK_CHARGE);
    check_charges_locked(1);
}

static void draining_locked(void) {
    REQUIRE(meo_closing && !drained && steps == 8);
    REQUIRE(providers[SHUTDOWN].acks == 1);
    check_retained_locked(1);
    ++drained;
    meo_signal();
}

static void acknowledge(Provider *p) {
    REQUIRE(p->stops == 1 && !p->acks && p->context);
    MeoCallbackRegistration *context = p->context;
    MeoCallbackDone done = p->done;
    p->context = NULL;
    p->done = NULL;
    p->post = NULL;
    ++p->acks;
    done(context);
}

#ifdef _WIN32
static DWORD WINAPI post_on_worker(void *argument) {
#else
static void *post_on_worker(void *argument) {
#endif
    Provider *p = argument;
    REQUIRE(p->post(p->context, 20) == 2);
    ++closed;
    ++returned;
    acknowledge(p);
    return 0;
}

void *provider_start(MeoCallbackInt64 post, void *context, MeoCallbackDone done) {
    REQUIRE(starts < N_PROVIDERS);
    unsigned index = starts++;
    if (index == REJECTED) {
        REQUIRE(post(context, 99) == 0);
        ++admitted;
        return NULL; /* nothing retained, no stop or acknowledgement */
    }
    Provider *p = &providers[index];
    p->context = context;
    p->post = post;
    p->done = done;
    if (index == BURST) {
        const int64_t values[] = {11, -7, 13, 14};
        for (unsigned i = 0; i < 4; ++i) {
            REQUIRE(post(context, values[i]) == 0);
            ++admitted;
        }
        REQUIRE(post(context, 99) == 1);
        ++full;
        REQUIRE(!delivered && p->context->count == 4);
    }
    return p;
}

void provider_stop(void *handle) {
    Provider *p = handle;
    REQUIRE(!p->stops && !p->acks && p->context);
    ++p->stops;
    REQUIRE(p->context->closed && !p->context->count && !p->context->waiter);
    if (p == &providers[DELAYED]) return;
    REQUIRE(p->post(p->context, 100) == 2);
    ++closed;
    acknowledge(p);
}

/* Keep the existing budget and fail the registration allocation immediately
   after reservation. Leave the allocator unavailable through error unwind. */
static unsigned armed, denied, refunded;
static int fail_reservation(void) {
    if (!armed) return 0;
    if (!denied && meo_heap == &meo_io_heap && meo_io_requests == 1 &&
        meo_io_buffer_bytes == MEO_CALLBACK_CHARGE) denied = 1;
    return denied;
}

void fail_registration(void) {
    REQUIRE(meo_isolate->io_budget);
    ledger_lock();
    armed = 1;
    ledger_unlock();
}

void check_refund(void) {
    ledger_lock();
    REQUIRE(armed && denied);
    armed = 0;
    ledger_unlock();
    meo_lock();
    check_charges_locked(0);
    REQUIRE(!meo_isolate->io_budget->slots && !meo_isolate->io_budget->bytes && starts == 1);
    meo_unlock();
    ++refunded;
}

void record_delivery(int64_t value) {
    const int64_t expected[] = {11, -7, 13};
    REQUIRE(starts == 2 && delivered < 3 && value == expected[delivered]);
    ++delivered;
}

static void check_parked_locked(unsigned index) {
    MeoCallbackRegistration *r = providers[index].context;
    REQUIRE(r && !r->closed && !r->count && r->waiter);
    REQUIRE(*meo_io_find_locked(r->waiter));
}

void checkpoint(int64_t step) {
    REQUIRE(step == steps);
    ++steps;
    meo_lock();
    switch (step) {
    case 0:
        REQUIRE(starts == 1 && admitted == 1 && !delivered);
        check_charges_locked(0);
        break;
    case 1: /* second handler threw */
    case 2: /* third delivered, fourth still pending */
        REQUIRE(delivered == step + 1);
        REQUIRE(providers[BURST].context->count == 4 - delivered);
        check_charges_locked(1);
        break;
    case 3:
        REQUIRE(providers[BURST].acks == 1);
        check_parked_locked(CANCELLED);
        break;
    case 4:
        REQUIRE(providers[CANCELLED].acks == 1);
        check_charges_locked(0);
        break;
    case 5:
        REQUIRE(providers[DELAYED].context && !providers[DELAYED].stops);
#ifdef _WIN32
        worker = CreateThread(NULL, 0, post_on_worker, &providers[DELAYED], 0, NULL);
        REQUIRE(worker);
#else
        REQUIRE(!pthread_create(&worker, NULL, post_on_worker, &providers[DELAYED]));
#endif
        wait_locked(&entered);
        break;
    case 6:
        check_retained_locked(0);
        break;
    case 7:
        check_parked_locked(SHUTDOWN);
        check_charges_locked(2);
        break;
    default:
        abort();
    }
    meo_unlock();
}

int main(int argc, char **argv) {
    int status = run_checked_program(argc, argv);
    if (status) return status;
    REQUIRE(drained == 1 && refunded == 1);
#ifdef _WIN32
    REQUIRE(WaitForSingleObject(worker, 10000) == WAIT_OBJECT_0 && CloseHandle(worker));
#else
    REQUIRE(!pthread_join(worker, NULL));
#endif
    REQUIRE(starts == N_PROVIDERS && returned == 1 && delivered == 3);
    REQUIRE(admitted == 5 && full == 1 && closed == 4);
    for (unsigned i = 0; i < N_PROVIDERS; ++i) {
        Provider *p = &providers[i];
        REQUIRE(!p->context && !p->post && !p->done);
        REQUIRE(p->stops == (i != REJECTED) && p->acks == p->stops);
    }
    check_charges_locked(0);
    REQUIRE(!meo_io_pending && !meo_io_waits && !meo_io_heap.bytes);
    REQUIRE(!live_count && !live_bytes && total_allocations == total_frees);
    printf("starts=%u admitted=%u full=%u closed=%u delivered=%u drained=%u\n",
           starts, admitted, full, closed, delivered, drained);
    return 0;
}
