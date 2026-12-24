/* One static entry per provider. Run after all isolate workers join. */
static Vo4ReadyCleanup *vo_ready_cleanups;
static void vo4_ready_cleanup(Vo4ReadyCleanup *entry, void (*release)(void)) {
    vo_lock();
    if (!entry->release) {
        entry->release = release;
        entry->next = vo_ready_cleanups;
        vo_ready_cleanups = entry;
    }
    vo_unlock();
}
#ifndef _WIN32
static void vo_event_shutdown(void);
#endif
static void vo_ready_cleanup_all(void) {
#ifndef _WIN32
    vo_event_shutdown();
#endif
    while (vo_ready_cleanups) {
        Vo4ReadyCleanup *entry = vo_ready_cleanups;
        vo_ready_cleanups = entry->next;
        entry->release();
        *entry = (Vo4ReadyCleanup){0};
    }
}
static void vo4_ready_oom(void) { vo_string_failure(); }
static VoIoBackend vo_ready_backend;
#ifdef VO4_RUNTIME_VALIDATE
static size_t vo_ready_deferred;
#endif
static void vo_ready_drain(void *context) {
    (void)context;
    for (size_t i = 0; vo_providers[i]; ++i) {
        vo_io_progress(&vo_ready_backend, "provider drain", i + 1);
        vo_providers[i]->drain();
    }
#ifdef VO4_RUNTIME_VALIDATE
    if (vo_ready_deferred) abort();
#endif
}
static VoIoBackend vo_ready_backend = {
    .name = "readiness", .mode = VO_IO_READINESS, .limit = VO4_IO_REQUESTS,
    .local_ack = 1, .await_disarm = 1, .drain = vo_ready_drain
};
/* The operation refunds all per-watch staging on withdrawal. */
static int vo4_ready_reserve(uint64_t id, size_t bytes) {
    vo_lock();
    VoIoOperation *op = *vo_io_find_locked(id);
    int ok = op && op->backend == &vo_ready_backend &&
             op->phase != VO_IO_CANCELLED && vo_io_grow_locked(op, bytes);
    vo_unlock();
    return ok;
}
static void vo4_ready_notify(uint64_t id) { vo_io_complete(&vo_ready_backend, id, 0, 0); }
static void vo4_ready_lock(void) { vo_lock(); }
static void vo4_ready_unlock(void) { vo_unlock(); }
static void vo4_ready_report(const char *label, int code) { vo_release_code(label, code); }
/* One-shot OS notifications. The provider owns the registration until
   disarm returns. Multiple events can share a single operation ID. */
#ifdef _WIN32
static VOID CALLBACK vo_event_signal(PVOID context, BOOLEAN timeout) {
    (void)timeout;
    vo4_ready_notify(((Vo4EventWatch *)context)->id);
}
static int vo4_event_arm(Vo4EventWatch *watch, uint64_t id, uintptr_t handle, int events) {
    (void)events;
    watch->id = id;
    HANDLE registration;
    if (!RegisterWaitForSingleObject(&registration, (HANDLE)handle, vo_event_signal,
                                     watch, INFINITE, WT_EXECUTEONLYONCE))
        return (int)GetLastError();
    watch->registration = registration;
    return 0;
}
static int vo4_event_disarm(Vo4EventWatch *watch) {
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
    Vo4EventWatch *head;
} vo_events;

static void vo_event_wake(void) {
    ssize_t sent;
    do { sent = write(vo_events.wake[1], "x", 1); } while (sent < 0 && errno == EINTR);
    if (sent < 0 && errno != EAGAIN) abort();
}

static void *vo_event_loop(void *unused) {
    (void)unused;
    struct pollfd local[64], *fds = local;
    size_t capacity = sizeof local / sizeof *local;
    vo_lock();
    while (!vo_events.closing) {
        /* Only the reactor removes entries. Additions prepend, leaving
           the captured suffix intact until this pass acknowledges it. */
        Vo4EventWatch *batch = vo_events.head;
        size_t n = vo_events.count + 1;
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
            while (read(vo_events.wake[0], bytes, sizeof bytes) > 0) {}
            fds[0] = (struct pollfd){vo_events.wake[0], POLLIN, 0};
            size_t i = 1;
            int withdraw = 0;
            for (Vo4EventWatch *w = batch; w; w = w->next) {
                withdraw |= w->cancelled;
                fds[i++] = (struct pollfd){w->fd, (short)w->events, 0};
            }
            vo_unlock();
            int rc;
            do { rc = poll(fds, n, withdraw ? 0 : -1); } while (rc < 0 && errno == EINTR);
            if (rc < 0) error = errno;
            vo_lock();
        }
        size_t i = 0;
        while (batch) {
            Vo4EventWatch *w = batch;
            batch = w->next;
            ++i;
            if (!w->cancelled && !error && !fds[i].revents) continue;
            uint64_t id = w->cancelled ? 0 : w->id;
            w->error = error ? error : (fds[i].revents & POLLNVAL) ? EBADF : 0;
            *w->link = w->next;
            if (w->next) w->next->link = w->link;
            w->link = NULL;
            --vo_events.count;
            if (!id) vo_signal();
            else {
                vo_unlock();
                vo4_ready_notify(id);
                vo_lock();
            }
        }
    }
    vo_unlock();
    if (fds != local) free(fds);
    return NULL;
}

static void vo_event_close(void) {
    for (int i = 0; i < 2; ++i)
        if (close(vo_events.wake[i])) vo4_ready_report("VO4 reactor close failed (code ", errno);
}
static int vo_event_start(void) {
#ifdef __APPLE__
    if (pipe(vo_events.wake)) return errno;
    for (int i = 0; i < 2; ++i) {
        if (fcntl(vo_events.wake[i], F_SETFD, FD_CLOEXEC) ||
            fcntl(vo_events.wake[i], F_SETFL, O_NONBLOCK)) {
            int error = errno;
            vo_event_close();
            return error;
        }
    }
#else
    if (pipe2(vo_events.wake, O_NONBLOCK | O_CLOEXEC)) return errno;
#endif
    int error = pthread_create(&vo_events.thread, NULL, vo_event_loop, NULL);
    if (error) vo_event_close();
    else vo_events.started = 1;
    return error;
}
static void vo_event_shutdown(void) {
    if (!vo_events.started) return;
    vo_lock();
    if (vo_events.head || vo_events.count) abort();
    vo_events.closing = 1;
    vo_event_wake();
    vo_unlock();
    if (pthread_join(vo_events.thread, NULL)) abort();
    vo_event_close();
    memset(&vo_events, 0, sizeof vo_events);
}
static int vo4_event_arm(Vo4EventWatch *w, uint64_t id, uintptr_t fd, int events) {
    vo_lock();
    int error = vo_events.started ? 0 : vo_event_start();
    if (!error) {
        *w = (Vo4EventWatch){id, vo_events.head, &vo_events.head, (int)fd, events, 0, 0};
        if (w->next) w->next->link = &w->next;
        vo_events.head = w;
        ++vo_events.count;
        vo_event_wake();
    }
    vo_unlock();
    return error;
}
static int vo4_event_disarm(Vo4EventWatch *w) {
    vo_lock();
    if (w->link) {
        w->cancelled = 1;
        vo_event_wake();
        while (w->link) vo_wait();
    }
    int error = w->error;
    vo_unlock();
    return error;
}
#endif
static Vo4ReadyResult vo_ready_error(const char *operation, int code) {
    return (Vo4ReadyResult){operation, code};
}

typedef struct VoReadyWatch VoReadyWatch;
typedef struct {
    VoObject header;
    uintptr_t handle;
    const Vo4ReadyProvider *provider;
    VoIsolate *isolate;
    VoReadyWatch *watch;
} VoReady;
struct VoReadyWatch {
    Vo4ReadyInterest interest;
    const Vo4ReadyProvider *provider;
    VoReady *owner;
};
static Vo4ReadyResult vo_ready_close(VoReady *owner) {
    const Vo4ReadyProvider *p = owner->provider;
    if (owner->isolate != vo_isolate) return vo_ready_error("close", p->closed);
    uintptr_t handle = owner->handle;
    owner->handle = p->invalid;
    if (handle == p->invalid) return (Vo4ReadyResult){0};
    if (!owner->watch) return p->release(handle);
    VoReadyWatch *watch = owner->watch;
    owner->watch = NULL;
    watch->owner = NULL;
#ifdef VO4_RUNTIME_VALIDATE
    __atomic_fetch_add(&vo_ready_deferred, 1, __ATOMIC_RELAXED);
#endif
    vo_io_complete(&vo_ready_backend, watch->interest.id, 0, 1);
    return (Vo4ReadyResult){0};
}
static void vo_ready_release(VoObject *object) {
    VoReady *owner = (VoReady *)object;
    VoReleaseErrors saved = vo_release_save();
    Vo4ReadyResult result = vo_ready_close(owner);
    if (result.operation) vo_release_code(owner->provider->close_error, (int)result.code);
    vo_release_restore(saved);
}
static const VoTypeInfo vo_ready_type = {sizeof(VoReady), vo_ready_release};
static VoReady *vo_ready_new(VoOwner *guard, const Vo4ReadyProvider *provider) {
    VoReady *owner = vo_new_owner(guard, &vo_ready_type);
    owner->provider = provider;
    owner->handle = provider->invalid;
    owner->isolate = vo_isolate;
    return owner;
}
static void vo_ready_unwatch(void *slot) {
    VoReadyWatch *watch = slot;
    const Vo4ReadyProvider *p = watch->provider;
    if (watch->interest.registered) p->disarm(&watch->interest);
    vo_io_abandon(watch->interest.id);
    if (watch->owner) watch->owner->watch = NULL;
    else {
        VoReleaseErrors saved = vo_release_save();
        Vo4ReadyResult result = p->release(watch->interest.fd);
#ifdef VO4_RUNTIME_VALIDATE
        if (!__atomic_fetch_sub(&vo_ready_deferred, 1, __ATOMIC_RELAXED)) abort();
#endif
        if (result.operation) vo_release_code(p->close_error, result.code);
        vo_release_restore(saved);
    }
}
static int vo_ready_watch(VoReadyWatch *watch, VoOwner *guard, VoReady *owner, unsigned kind) {
    const Vo4ReadyProvider *p = owner->provider;
    if (owner->isolate != vo_isolate || owner->handle == p->invalid || owner->watch)
        return p->closed;
    uint64_t id = vo_io_start(&vo_ready_backend, 0, NULL);
    if (!id) return p->busy;
    *watch = (VoReadyWatch){{id, owner->handle, kind, 0}, p, owner};
    owner->watch = watch;
    vo_track_value(guard, watch, vo_ready_unwatch, NULL);
    int code = p->arm(&watch->interest);
    if (code) vo_release_owner();
    return code;
}
static uint64_t vo_ready_deadline(int64_t ms) {
    vo_task_prepare_wait();
    return ms < 0 ? UINT64_MAX : vo_deadline_after((uint64_t)ms);
}

/* Reserve the reporter before native acquisition, never during shutdown. */
static int vo_ready_monitor(void) {
    vo_lock();
    int available = !vo_closing && (vo_worker_count || (vo_workers && vo_choose_worker_locked()));
    if (available) vo_io_monitor_required = 1;
    vo_unlock();
    return available;
}
/* A provider can request a watch before starting a native operation.
   The guard remains installed until the final step consumes its event. */
static Vo4ReadyResult vo_ready_create(VoReady *out, VoReady *source, Vo4ReadyStep step,
                                      VoString text, int64_t number, int wait, int64_t ms,
                                      const Vo4ReadyArgument *arguments, size_t argument_count) {
    const Vo4ReadyProvider *p = out->provider;
    uint64_t deadline = wait ? vo_ready_deadline(ms) : 0;
    if (ms < -1) return vo_ready_error("timeout", p->argument);
    if (source && (source->provider != p || source->isolate != vo_isolate))
        return vo_ready_error("owner", p->closed);
    if (!vo_ready_monitor()) return vo_ready_error("watch", p->busy);
    VoReady *target = source ? source : out;
    VoReadyWatch watch = {0};
    VoOwner guard;
    Vo4ReadyResult result;
    unsigned phase = 0;
    for (;;) {
        Vo4ReadyCall call = {.handle = target->handle, .created = out->handle,
            .text = (const char *)text.bytes, .size = text.length, .number = number, .phase = phase,
            .arguments = arguments, .argument_count = argument_count};
        result = step(&call);
        out->handle = call.created;
        if (result.operation || !result.interest) break;
        if (!wait || (phase && result.arm)) abort();
        if (!result.arm && !watch.owner && vo_millis() >= deadline) {
            result = vo_ready_error("timeout", p->timeout);
            break;
        }
        if (!watch.owner) {
            int code = vo_ready_watch(&watch, &guard, target, result.interest);
            if (code) return vo_ready_error("watch", code);
        }
        if (result.arm) { phase = 1; continue; }
        int ready = vo_io_wait_ready(watch.interest.id, deadline);
        if (!watch.owner) {
            vo_release_owner();
            return vo_ready_error("watch", p->closed);
        }
        if (!ready) { result = vo_ready_error("timeout", p->timeout); break; }
        if (phase == 1) {
            phase = 2;
            call.phase = phase;
            result = step(&call);
            break;
        }
        vo_release_owner();
        watch.owner = NULL;
        phase = 2;
    }
    if (watch.owner) vo_release_owner();
    return result;
}
/* Local state stays owned by the calling task. A zero ID synchronously
   withdraws the registration before the state can be destroyed. */
typedef int64_t (*VoLocalArm)(uint8_t *, uint64_t);
typedef struct {
    uint8_t *state;
    VoLocalArm arm;
    uint64_t id;
    int64_t status;
} VoLocalWatch;
static void vo_ready_local_stop(void *slot) {
    VoLocalWatch *watch = slot;
    watch->status = watch->arm(watch->state, 0);
    vo_io_abandon(watch->id);
}
static int64_t vo_ready_local(VoNativeResource *resource, VoLocalArm arm, int64_t ms) {
    uint64_t deadline = vo_ready_deadline(ms);
    if (ms < -1 || !vo_ready_monitor()) return -1;
    VoLocalWatch watch = {vo_native_resource_borrow(resource), arm};
    watch.id = vo_io_start(&vo_ready_backend, 0, NULL);
    if (!watch.id) return -1;
    VoOwner guard;
    vo_track_value(&guard, &watch, vo_ready_local_stop, NULL);
    int64_t status = arm(watch.state, watch.id);
    if (!status) status = vo_io_wait_ready(watch.id, deadline);
    vo_release_owner();
    return watch.status ? watch.status : status;
}
static Vo4ReadyResult vo_ready_query(VoReady *owner, Vo4ReadyStep step) {
    if (owner->isolate != vo_isolate) return vo_ready_error("owner", owner->provider->closed);
    return step(&(Vo4ReadyCall){.handle = owner->handle});
}
static Vo4ReadyResult vo_ready_transfer(VoReady *owner, Vo4ReadyStep step, VoNativeBuffer *buffer,
                                         int64_t offset, int64_t length, int64_t ms, int output) {
    const Vo4ReadyProvider *p = owner->provider;
    uint64_t deadline = vo_ready_deadline(ms);
    if (ms < -1) return vo_ready_error("timeout", p->argument);
    if (owner->isolate != vo_isolate) return vo_ready_error("owner", p->closed);
    VoIoDestination dst;
    VoOwner weak;
    if (offset < 0 || length <= 0 || (uint64_t)offset > SIZE_MAX || (uint64_t)length > SIZE_MAX ||
        !vo_io_capture(&dst, &weak, buffer, (size_t)offset, (size_t)length))
        return vo_ready_error("range", p->argument);
    Vo4ReadyResult result;
    size_t used = 0;
    for (;;) {
        vo_co_checkpoint();
        {
            unsigned char *bytes = vo_io_resolve(&dst);
            if (!bytes) { result = vo_ready_error("range", p->argument); break; }
            Vo4ReadyCall call = {.handle = owner->handle, .size = dst.length - used};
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
        if (vo_millis() >= deadline) { result = vo_ready_error("timeout", p->timeout); break; }
        if (!result.interest) continue;
        VoReadyWatch watch;
        VoOwner guard;
        int code = vo_ready_watch(&watch, &guard, owner, result.interest);
        if (code) { result = vo_ready_error("watch", code); break; }
        int ready = vo_io_wait_ready(watch.interest.id, deadline);
        vo_release_owner();
        if (!watch.owner) { result = vo_ready_error("watch", p->closed); break; }
        if (!ready) { result = vo_ready_error("timeout", p->timeout); break; }
    }
    vo_release_owner();
    return result;
}
