/* One static entry per provider. Run after all isolate workers join. */
static MeoReadyCleanup *meo_ready_cleanups;
static void meo_ready_cleanup(MeoReadyCleanup *entry, void (*release)(void)) {
    meo_lock();
    if (!entry->release) {
        entry->release = release;
        entry->next = meo_ready_cleanups;
        meo_ready_cleanups = entry;
    }
    meo_unlock();
}
#ifndef _WIN32
static void meo_event_shutdown(void);
#endif
static void meo_ready_cleanup_all(void) {
#ifndef _WIN32
    meo_event_shutdown();
#endif
    while (meo_ready_cleanups) {
        MeoReadyCleanup *entry = meo_ready_cleanups;
        meo_ready_cleanups = entry->next;
        entry->release();
        *entry = (MeoReadyCleanup){0};
    }
}
static void meo_ready_oom(void) { meo_string_failure(); }
static MeoIoBackend meo_ready_backend;
#ifdef MEO_RUNTIME_VALIDATE
static size_t meo_ready_deferred;
#endif
static void meo_ready_drain(void *context) {
    (void)context;
    for (size_t i = 0; meo_providers[i]; ++i) {
        meo_io_progress(&meo_ready_backend, "provider drain", i + 1);
        meo_providers[i]->drain();
    }
#ifdef MEO_RUNTIME_VALIDATE
    if (meo_ready_deferred) abort();
#endif
}
static MeoIoBackend meo_ready_backend = {
    .name = "readiness", .mode = MEO_IO_READINESS, .limit = MEO_IO_REQUESTS,
    .local_ack = 1, .await_disarm = 1, .drain = meo_ready_drain
};
/* The operation refunds all per-watch staging on withdrawal. */
static int meo_ready_reserve(uint64_t id, size_t bytes) {
    meo_lock();
    MeoIoOperation *op = *meo_io_find_locked(id);
    int ok = op && op->backend == &meo_ready_backend &&
             op->phase != MEO_IO_CANCELLED && meo_io_grow_locked(op, bytes);
    meo_unlock();
    return ok;
}
static void meo_ready_notify(uint64_t id) { meo_io_complete(&meo_ready_backend, id, 0, 0); }
static void meo_ready_lock(void) { meo_lock(); }
static void meo_ready_unlock(void) { meo_unlock(); }
static void meo_ready_report(const char *label, int code) { meo_release_code(label, code); }
/* One-shot OS notifications. The provider owns the registration until
   disarm returns. Multiple events can share a single operation ID. */
#ifdef _WIN32
static VOID CALLBACK meo_event_signal(PVOID context, BOOLEAN timeout) {
    (void)timeout;
    meo_ready_notify(((MeoEventWatch *)context)->id);
}
static int meo_event_arm(MeoEventWatch *watch, uint64_t id, uintptr_t handle, int events) {
    (void)events;
    watch->id = id;
    HANDLE registration;
    if (!RegisterWaitForSingleObject(&registration, (HANDLE)handle, meo_event_signal,
                                     watch, INFINITE, WT_EXECUTEONLYONCE))
        return (int)GetLastError();
    watch->registration = registration;
    return 0;
}
static int meo_event_disarm(MeoEventWatch *watch) {
    /* Synchronous withdrawal also waits for a callback already in flight. */
    if (watch->registration && !UnregisterWaitEx(watch->registration, INVALID_HANDLE_VALUE))
        abort();
    watch->registration = NULL;
    return 0;
}
#else
#include <poll.h>
#include <fcntl.h>
static struct {
    pthread_t thread;
    int wake[2], started, closing;
    size_t count;
    MeoEventWatch *head;
} meo_events;

static void meo_event_wake(void) {
    ssize_t sent;
    do { sent = write(meo_events.wake[1], "x", 1); } while (sent < 0 && errno == EINTR);
    if (sent < 0 && errno != EAGAIN) abort();
}

static void *meo_event_loop(void *unused) {
    (void)unused;
    struct pollfd local[64], *fds = local;
    size_t capacity = sizeof local / sizeof *local;
    meo_lock();
    while (!meo_events.closing) {
        /* Only the reactor removes entries. Additions prepend, leaving
           the captured suffix intact until this pass acknowledges it. */
        MeoEventWatch *batch = meo_events.head;
        size_t n = meo_events.count + 1;
        int error = 0;
        if (n > capacity) {
            size_t room = n + n / 2;
            struct pollfd *grown = room >= n && room <= SIZE_MAX / sizeof *fds
                ? malloc(room * sizeof *fds) : NULL;
            if (!grown) error = ENOMEM;
            else {
                if (fds != local) free(fds);
                fds = grown;
                capacity = room;
            }
        }
        if (!error) {
            /* Drain under the registry lock so a later change always
               leaves a wake byte for the snapshot we are about to park. */
            char bytes[256];
            while (read(meo_events.wake[0], bytes, sizeof bytes) > 0) {}
            fds[0] = (struct pollfd){meo_events.wake[0], POLLIN, 0};
            size_t i = 1;
            int withdraw = 0;
            for (MeoEventWatch *w = batch; w; w = w->next) {
                withdraw |= w->cancelled;
                fds[i++] = (struct pollfd){w->fd, (short)w->events, 0};
            }
            meo_unlock();
            int rc;
            do { rc = poll(fds, n, withdraw ? 0 : -1); } while (rc < 0 && errno == EINTR);
            if (rc < 0) error = errno;
            meo_lock();
        }
        size_t i = 0;
        while (batch) {
            MeoEventWatch *w = batch;
            batch = w->next;
            ++i;
            if (!w->cancelled && !error && !fds[i].revents) continue;
            uint64_t id = w->cancelled ? 0 : w->id;
            w->error = error ? error : (fds[i].revents & POLLNVAL) ? EBADF : 0;
            *w->link = w->next;
            if (w->next) w->next->link = w->link;
            w->link = NULL;
            --meo_events.count;
            if (!id) meo_signal();
            else {
                meo_unlock();
                meo_ready_notify(id);
                meo_lock();
            }
        }
    }
    meo_unlock();
    if (fds != local) free(fds);
    return NULL;
}

static void meo_event_close(void) {
    for (int i = 0; i < 2; ++i)
        if (close(meo_events.wake[i])) meo_ready_report("MEO reactor close failed (code ", errno);
}
static int meo_event_start(void) {
#ifdef __APPLE__
    if (pipe(meo_events.wake)) return errno;
    for (int i = 0; i < 2; ++i) {
        if (fcntl(meo_events.wake[i], F_SETFD, FD_CLOEXEC) ||
            fcntl(meo_events.wake[i], F_SETFL, O_NONBLOCK)) {
            int error = errno;
            meo_event_close();
            return error;
        }
    }
#else
    if (pipe2(meo_events.wake, O_NONBLOCK | O_CLOEXEC)) return errno;
#endif
    int error = pthread_create(&meo_events.thread, NULL, meo_event_loop, NULL);
    if (error) meo_event_close();
    else meo_events.started = 1;
    return error;
}
static void meo_event_shutdown(void) {
    if (!meo_events.started) return;
    meo_lock();
    if (meo_events.head || meo_events.count) abort();
    meo_events.closing = 1;
    meo_event_wake();
    meo_unlock();
    if (pthread_join(meo_events.thread, NULL)) abort();
    meo_event_close();
    memset(&meo_events, 0, sizeof meo_events);
}
static int meo_event_arm(MeoEventWatch *w, uint64_t id, uintptr_t fd, int events) {
    meo_lock();
    int error = meo_events.started ? 0 : meo_event_start();
    if (!error) {
        *w = (MeoEventWatch){id, meo_events.head, &meo_events.head, (int)fd, events, 0, 0};
        if (w->next) w->next->link = &w->next;
        meo_events.head = w;
        ++meo_events.count;
        meo_event_wake();
    }
    meo_unlock();
    return error;
}
static int meo_event_disarm(MeoEventWatch *w) {
    meo_lock();
    if (w->link) {
        w->cancelled = 1;
        meo_event_wake();
        while (w->link) meo_wait();
    }
    int error = w->error;
    meo_unlock();
    return error;
}
#endif
static MeoReadyResult meo_ready_error(const char *operation, int code) {
    return (MeoReadyResult){operation, code};
}

typedef struct MeoReadyWatch MeoReadyWatch;
typedef struct {
    MeoObject header;
    uintptr_t handle;
    const MeoReadyProvider *provider;
    MeoIsolate *isolate;
    MeoReadyWatch *watch;
} MeoReady;
struct MeoReadyWatch {
    MeoReadyInterest interest;
    const MeoReadyProvider *provider;
    MeoReady *owner;
};
static MeoReadyResult meo_ready_close(MeoReady *owner) {
    const MeoReadyProvider *p = owner->provider;
    if (owner->isolate != meo_isolate) return meo_ready_error("close", p->closed);
    uintptr_t handle = owner->handle;
    owner->handle = p->invalid;
    if (handle == p->invalid) return (MeoReadyResult){0};
    if (!owner->watch) return p->release(handle);
    MeoReadyWatch *watch = owner->watch;
    owner->watch = NULL;
    watch->owner = NULL;
#ifdef MEO_RUNTIME_VALIDATE
    __atomic_fetch_add(&meo_ready_deferred, 1, __ATOMIC_RELAXED);
#endif
    meo_io_complete(&meo_ready_backend, watch->interest.id, 0, 1);
    return (MeoReadyResult){0};
}
static void meo_ready_release(MeoObject *object) {
    MeoReady *owner = (MeoReady *)object;
    MeoReleaseErrors saved = meo_release_save();
    MeoReadyResult result = meo_ready_close(owner);
    if (result.operation) meo_release_code(owner->provider->close_error, (int)result.code);
    meo_release_restore(saved);
}
static const MeoTypeInfo meo_ready_type = {sizeof(MeoReady), meo_ready_release};
static MeoReady *meo_ready_new(MeoOwner *guard, const MeoReadyProvider *provider) {
    MeoReady *owner = meo_new_owner(guard, &meo_ready_type);
    owner->provider = provider;
    owner->handle = provider->invalid;
    owner->isolate = meo_isolate;
    return owner;
}
static void meo_ready_unwatch(void *slot) {
    MeoReadyWatch *watch = slot;
    const MeoReadyProvider *p = watch->provider;
    if (watch->interest.registered) p->disarm(&watch->interest);
    meo_io_abandon(watch->interest.id);
    if (watch->owner) watch->owner->watch = NULL;
    else {
        MeoReleaseErrors saved = meo_release_save();
        MeoReadyResult result = p->release(watch->interest.fd);
#ifdef MEO_RUNTIME_VALIDATE
        if (!__atomic_fetch_sub(&meo_ready_deferred, 1, __ATOMIC_RELAXED)) abort();
#endif
        if (result.operation) meo_release_code(p->close_error, result.code);
        meo_release_restore(saved);
    }
}
static int meo_ready_watch(MeoReadyWatch *watch, MeoOwner *guard, MeoReady *owner, unsigned kind) {
    const MeoReadyProvider *p = owner->provider;
    if (owner->isolate != meo_isolate || owner->handle == p->invalid || owner->watch)
        return p->closed;
    uint64_t id = meo_io_start(&meo_ready_backend, 0, NULL);
    if (!id) return p->busy;
    *watch = (MeoReadyWatch){{id, owner->handle, kind, 0}, p, owner};
    owner->watch = watch;
    meo_track_value(guard, watch, meo_ready_unwatch, NULL);
    int code = p->arm(&watch->interest);
    if (code) meo_release_owner();
    return code;
}
static uint64_t meo_ready_deadline(int64_t ms) {
    meo_task_prepare_wait();
    return ms < 0 ? UINT64_MAX : meo_deadline_after((uint64_t)ms);
}

/* Reserve the reporter before native acquisition, never during shutdown. */
static int meo_ready_monitor(void) {
    meo_lock();
    int available = !meo_closing && (meo_worker_count || (meo_workers && meo_choose_worker_locked()));
    if (available) meo_io_monitor_required = 1;
    meo_unlock();
    return available;
}
/* A provider can request a watch before starting a native operation.
   The guard remains installed until the final step consumes its event. */
static MeoReadyResult meo_ready_create(MeoReady *out, MeoReady *source, MeoReadyStep step,
                                      MeoString text, int64_t number, int wait, int64_t ms,
                                      const MeoReadyArgument *arguments, size_t argument_count) {
    const MeoReadyProvider *p = out->provider;
    uint64_t deadline = wait ? meo_ready_deadline(ms) : 0;
    if (ms < -1) return meo_ready_error("timeout", p->argument);
    if (source && (source->provider != p || source->isolate != meo_isolate))
        return meo_ready_error("owner", p->closed);
    if (!meo_ready_monitor()) return meo_ready_error("watch", p->busy);
    MeoReady *target = source ? source : out;
    MeoReadyWatch watch = {0};
    MeoOwner guard;
    MeoReadyResult result;
    unsigned phase = 0;
    for (;;) {
        MeoReadyCall call = {.handle = target->handle, .created = out->handle,
            .text = (const char *)text.bytes, .size = text.length, .number = number, .phase = phase,
            .arguments = arguments, .argument_count = argument_count};
        result = step(&call);
        out->handle = call.created;
        if (result.operation || !result.interest) break;
        if (!wait || (phase && result.arm)) abort();
        if (!result.arm && !watch.owner && meo_millis() >= deadline) {
            result = meo_ready_error("timeout", p->timeout);
            break;
        }
        if (!watch.owner) {
            int code = meo_ready_watch(&watch, &guard, target, result.interest);
            if (code) return meo_ready_error("watch", code);
        }
        if (result.arm) { phase = 1; continue; }
        int ready = meo_io_wait_ready(watch.interest.id, deadline);
        if (!watch.owner) {
            meo_release_owner();
            return meo_ready_error("watch", p->closed);
        }
        if (!ready) { result = meo_ready_error("timeout", p->timeout); break; }
        if (phase == 1) {
            phase = 2;
            call.phase = phase;
            result = step(&call);
            break;
        }
        meo_release_owner();
        watch.owner = NULL;
        phase = 2;
    }
    if (watch.owner) meo_release_owner();
    return result;
}
/* Local state stays owned by the calling task. A zero ID synchronously
   withdraws the registration before the state can be destroyed. */
typedef int64_t (*MeoLocalArm)(uint8_t *, uint64_t);
typedef struct {
    uint8_t *state;
    MeoLocalArm arm;
    uint64_t id;
    int64_t status;
} MeoLocalWatch;
static void meo_ready_local_stop(void *slot) {
    MeoLocalWatch *watch = slot;
    watch->status = watch->arm(watch->state, 0);
    meo_io_abandon(watch->id);
}
static int64_t meo_ready_local(MeoNativeResource *resource, MeoLocalArm arm, int64_t ms) {
    uint64_t deadline = meo_ready_deadline(ms);
    if (ms < -1 || !meo_ready_monitor()) return -1;
    MeoLocalWatch watch = {meo_native_resource_borrow(resource), arm};
    watch.id = meo_io_start(&meo_ready_backend, 0, NULL);
    if (!watch.id) return -1;
    MeoOwner guard;
    meo_track_value(&guard, &watch, meo_ready_local_stop, NULL);
    int64_t status = arm(watch.state, watch.id);
    if (!status) status = meo_io_wait_ready(watch.id, deadline);
    meo_release_owner();
    return watch.status ? watch.status : status;
}
static MeoReadyResult meo_ready_query(MeoReady *owner, MeoReadyStep step) {
    if (owner->isolate != meo_isolate) return meo_ready_error("owner", owner->provider->closed);
    return step(&(MeoReadyCall){.handle = owner->handle});
}
static MeoReadyResult meo_ready_transfer(MeoReady *owner, MeoReadyStep step, MeoNativeBuffer *buffer,
                                         int64_t offset, int64_t length, int64_t ms, int output) {
    const MeoReadyProvider *p = owner->provider;
    uint64_t deadline = meo_ready_deadline(ms);
    if (ms < -1) return meo_ready_error("timeout", p->argument);
    if (owner->isolate != meo_isolate) return meo_ready_error("owner", p->closed);
    MeoIoDestination dst;
    MeoOwner weak;
    if (offset < 0 || length <= 0 || (uint64_t)offset > SIZE_MAX || (uint64_t)length > SIZE_MAX ||
        !meo_io_capture(&dst, &weak, buffer, (size_t)offset, (size_t)length))
        return meo_ready_error("range", p->argument);
    MeoReadyResult result;
    size_t used = 0;
    for (;;) {
        meo_co_checkpoint();
        {
            unsigned char *bytes = meo_io_resolve(&dst);
            if (!bytes) { result = meo_ready_error("range", p->argument); break; }
            MeoReadyCall call = {.handle = owner->handle, .size = dst.length - used};
            if (output) call.output = bytes + used; else call.input = bytes + used;
            result = step(&call);
        }
        if (result.operation) break;
        if (!result.interest) {
            if (result.value < 0 || (uint64_t)result.value > dst.length - used) abort();
            used += (size_t)result.value;
            if (!result.again || used == dst.length) { result.value = (int64_t)used; break; }
            if (output || !result.value) abort();
        }
        if (meo_millis() >= deadline) { result = meo_ready_error("timeout", p->timeout); break; }
        if (!result.interest) continue;
        MeoReadyWatch watch;
        MeoOwner guard;
        int code = meo_ready_watch(&watch, &guard, owner, result.interest);
        if (code) { result = meo_ready_error("watch", code); break; }
        int ready = meo_io_wait_ready(watch.interest.id, deadline);
        meo_release_owner();
        if (!watch.owner) { result = meo_ready_error("watch", p->closed); break; }
        if (!ready) { result = meo_ready_error("timeout", p->timeout); break; }
    }
    meo_release_owner();
    return result;
}
