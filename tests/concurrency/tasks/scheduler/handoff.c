/* Test-only simulation of a lowering at the task publication boundary.
   Compile the generated program once, unmodified, through the regular ledger. */
#include "../../../memory/allocations/providers/allocation_probe.c"

static MeoReadyProvider counted;
static const MeoReadyProvider *original;
static int entered, committed, released, armed, disarmed;
static const char *mode;
static uintptr_t accepted;

static MeoReadyResult counted_close(uintptr_t fd) {
    if (fd != accepted || ++released != 1) abort();
    MeoReadyResult result = original->release(fd);
    if (result.operation || fcntl((int)fd, F_GETFD) != -1 || errno != EBADF) abort();
    return result;
}

static void counted_disarm(MeoReadyInterest *op) {
    original->disarm(op);
    ++disarmed;
}

static void report_handoff(void) {
    fprintf(stderr, "move %d entry %d close %d armed %d disarmed %d\n",
            committed, entered, released, armed, disarmed);
    if (released != 1 || armed != disarmed || meo_ready_deferred || meo_io_pending) abort();
}

typedef struct { MeoObject header; MeoReady *peer; } TrialEnvironment;
static const MeoTypeInfo trial_environment = {sizeof(TrialEnvironment)};
static const MeoTypeInfo trial_handle = {sizeof(MeoTaskHandle), meo_task_destroy};

int64_t trial_early(void) {
    const char *scenario = getenv("MEO_HANDOFF");
    return scenario && !strcmp(scenario, "early");
}

static void deny_offset(unsigned n) {
    ledger_lock();
    fail_at = attempts + n;
    ledger_unlock();
}

/* Active lexical and exception scopes can hold the address of a moved
   local as their cleanup boundary. Keep its slot, with nothing to drop. */
static void moved_slot(void *unused) { (void)unused; }

static void handler(MeoObject *env, void *result) {
    MeoReady *peer = ((TrialEnvironment *)env)->peer;
    if (!committed || !peer || peer->handle != accepted || entered++) abort();
    int early = trial_early();
    if (early || !strcmp(mode, "park") || !strcmp(mode, "deadline") || !strcmp(mode, "child_oom")) {
        MeoOwner guard;
        MeoReadyWatch watch;
        if (meo_ready_watch(&watch, &guard, peer, MEO_TCP_READ)) abort();
        ++armed;
        if (!strcmp(mode, "child_oom")) {
            MeoOwner local;
            deny_offset(1);
            meo_new_owner(&local, &trial_environment);
            abort();
        }
        uint64_t end = meo_ready_deadline(!strcmp(mode, "deadline") ? 5 : 3000);
        if (meo_io_wait_ready(watch.interest.id, end) != early) abort();
        char byte;
        if (early && recv((int)accepted, &byte, 1, 0) != 0) abort();
        meo_release_owner();
        if (!strcmp(mode, "park")) abort();
    }
    *(int64_t *)result = 42;
}

void trial_launch(void) {
    mode = getenv("MEO_HANDOFF");
    if (!mode) abort();
    MeoOwner *mark = meo_owners, *source = mark;
    while (source && (!source->object || source->object->type != &meo_ready_type))
        source = source->previous;
    if (!source) abort();
    MeoReady *peer = (MeoReady *)source->object;
    if (peer->watch || peer->isolate != meo_isolate || peer->handle == peer->provider->invalid) abort();
    accepted = peer->handle;
    original = peer->provider;
    counted = *original;
    counted.release = counted_close;
    counted.disarm = counted_disarm;
    peer->provider = &counted;
    if (atexit(report_handoff)) abort();

    MeoOwner task_guard, env_guard, await_guard;
    MeoTask *observed;
    if (!strcmp(mode, "deny_handle")) deny_offset(1);
    if (!strcmp(mode, "deny_environment")) deny_offset(2);
    MeoTaskHandle *job = meo_new_owner(&task_guard, &trial_handle);
    TrialEnvironment *env = meo_new_owner(&env_guard, &trial_environment);
    if (!strcmp(mode, "deny_task")) deny_offset(1);
    if (!strcmp(mode, "deny_result")) deny_offset(2);
    meo_task_launch(job, &env_guard, handler, sizeof(int64_t), NULL);

    /* Same isolate, no checkpoint or fallible operation between queueing
       and installation. Keep the parent's cleanup boundary intact. */
    *source = (MeoOwner){.previous = source->previous, .drop_value = moved_slot};
    meo_link_child(&env->header, &peer->header);
    env->peer = peer;
    committed = 1;
    if (!strcmp(mode, "park")) {
        while (!armed) meo_task_yield();
    } else if (strcmp(mode, "before")) {
        static const MeoTraceFunction site = {"trial_launch", __FILE__};
        MeoTask *task = meo_task_await(&job->header, &await_guard, &observed, (MeoTraceEntry){&site, __LINE__});
        if (!task || *(int64_t *)task->result != 42) abort();
    }
    meo_cleanup_to(mark);
}
