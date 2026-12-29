static void meo_isolate_cancel(MeoTask *proxy) {
    MeoIsolate *child = proxy->child;
    meo_lock();
    int pending = !child->done;
    if (pending) {
        __atomic_store_n(&child->stop, 1, __ATOMIC_RELEASE);
        meo_notify_locked(child);
    }
    meo_unlock();
    if (pending) {
        proxy->co.cancel_requested = 1;
#ifdef MEO_DEBUG_TASKS
        proxy->debug_link.words[5] = 1;
#endif
        meo_task_wake(proxy, 1);
    }
}
static void meo_collect_children(MeoIsolate *job) {
    MeoIsolate **link = &job->children;
    while (*link) {
        MeoIsolate *child = *link;
        MeoTask *proxy = child->proxy;
        meo_lock();
        int done = child->done;
        meo_unlock();
        if (!done) {
            if (job->drained || meo_isolate_stopping() || meo_active_runtime->coroutine_fatal)
                meo_task_cancel(proxy);
            link = &child->sibling;
            continue;
        }
        *link = child->sibling;
        proxy->child = NULL;
        proxy->finished = 1;
#ifdef MEO_DEBUG_TASKS
        meo_debug_task_finish(proxy);
#endif
        meo_task_wake(proxy, proxy->co.cancel_requested);
        meo_task_release(&proxy);
        free(child);
        meo_lock(); --meo_isolate_count; meo_unlock();
    }
}
static int meo_isolate_turn(MeoIsolate *job) {
    meo_isolate = job;
    meo_heap = job->proxy ? &job->proxy->child_heap : &meo_main_heap;
    meo_active_runtime = job->parent ? &job->runtime : &meo_default_runtime;
    meo_ready = job->ready; meo_tail = job->tail;
    MeoTask *root = &job->root;
    if (!job->started) {
        job->started = 1;
        if (job->parent) {
#ifdef MEO_RUNTIME_VALIDATE
            meo_debug_register_allocation(meo_allocation(root->environment.object));
#endif
            meo_track_static_owner(&root->environment, root->environment.object);
        }
        if (meo_isolate_stopping() || meo_active_runtime->coroutine_fatal) root->finished = 1;
        else if (!meo_reserve_emergency_awaits() || !meo_stack_init(root, "MEO isolate stack allocation failed\n")) {
            meo_active_runtime->coroutine_fatal = root->finished = 1;
        } else {
            if (!meo_co_init(&root->co)) abort();
            root->co.retain_error = job->parent != NULL;
            meo_task_queue(root, 0);
        }
    }
    meo_collect_children(job);
#ifdef MEO_ASYNC_OPERATIONS
    meo_io_collect();
#endif
#ifdef MEO_CHANNELS
    meo_channel_collect();
#endif
    if (meo_isolate_stopping())
        for (MeoCoroutineState *co = meo_active_runtime->coroutines; co; co = co->next)
            meo_task_cancel((MeoTask *)co);
    if (meo_ready) meo_task_dispatch(root);
    if (!job->parent && (root->finished || meo_active_runtime->coroutine_fatal) && !meo_isolate_stopping()) {
        meo_lock();
        __atomic_store_n(&meo_shutdown_requested, 1, __ATOMIC_RELEASE);
        meo_signal(); meo_unlock();
    }
    job->ready = meo_ready; job->tail = meo_tail;
    if (!root->finished || meo_live_stacks) return 0;
    if (!job->drained) {
        job->drained = 1;
        if (job->proxy) {
            /* A sibling can fail fatally while the root error is retained. */
            if (meo_active_runtime->coroutine_fatal)
                snprintf(job->proxy->failure, sizeof(job->proxy->failure), "fatal runtime failure");
            else if (root->co.error)
                snprintf(job->proxy->failure, sizeof(job->proxy->failure), "%s at %s:%d",
                         root->co.error->name, root->co.error->path, root->co.error->line);
        }
        meo_exception_record_drop(&root->co.error);
        for (MeoIsolate *child = job->children; child; child = child->sibling)
            meo_task_cancel(child->proxy);
    }
    if (job->children) return 0;
    if (meo_active_runtime->stack_charge_kib) abort();
    if (!meo_static_cleanup_done && !meo_co_shutdown()) abort();
#ifdef MEO_ASYNC_OPERATIONS
    /* A detached handle still needs this worker for its final release. */
    meo_lock();
    int retiring = job->retiring != 0;
    if (!retiring) meo_io_detach_budget_locked(job);
    meo_unlock();
    if (retiring) return 0;
#endif
    meo_release_emergency_awaits();
    return 1;
}
#ifdef _WIN32
static DWORD WINAPI meo_worker_run(void *arg) {
    meo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
#else
static void *meo_worker_run(void *arg) {
#endif
    MeoWorker *worker = arg;
    meo_lock();
    for (;;) {
#ifdef MEO_ASYNC_OPERATIONS
        for (;;) {
            uint64_t next = meo_io_deadline_locked();
            if (worker->head || meo_closing) break;
            meo_io_sleep_locked(next);
        }
#else
        while (!worker->head && !meo_closing) meo_wait();
#endif
        if (!worker->head) break;
        MeoIsolate *job = worker->head;
        worker->head = job->next; job->next = NULL;
        if (!worker->head) worker->tail = NULL;
        job->queued = 0;
        meo_unlock();
#ifdef _WIN32
        if (!meo_scheduler_stack) {
            job->runtime.coroutine_fatal = 1;
            fputs("MEO worker fiber initialization failed\n", stderr);
        }
#endif
        int done = meo_isolate_turn(job);
        meo_active_runtime = &meo_default_runtime; meo_isolate = NULL; meo_heap = &meo_main_heap;
        meo_lock();
        if (done) {
            if (job->queued) {
                MeoIsolate **link = &worker->head, *prev = NULL;
                while (*link != job) { prev = *link; link = &prev->next; }
                *link = job->next;
                if (worker->tail == job) worker->tail = prev;
            }
            job->done = 1;
            meo_notify_locked(job->parent);
        } else if (job->ready) {
            /* This worker is already awake and owns the pinned queue.
               Append at its tail before checking the next runnable job. */
            meo_enqueue_locked(job);
        }
    }
#ifdef MEO_ASYNC_OPERATIONS
    if (worker == meo_workers && (meo_io_last_backend || meo_io_monitor_required)) meo_io_monitor_locked();
#endif
    meo_unlock();
#ifdef _WIN32
    if (meo_scheduler_stack && !ConvertFiberToThread()) abort();
#endif
    return 0;
}
static MeoWorker *meo_choose_worker_locked(void) {
    if (meo_worker_count == meo_worker_limit) return &meo_workers[meo_next_worker++ % meo_worker_count];
    MeoWorker *worker = &meo_workers[meo_worker_count];
#ifdef _WIN32
    worker->thread = CreateThread(NULL, 0, meo_worker_run, worker, 0, NULL);
    if (!worker->thread) return NULL;
#else
    if (pthread_create(&worker->thread, NULL, meo_worker_run, worker)) return NULL;
#endif
    ++meo_worker_count;
    return worker;
}
static void meo_isolate_launch(MeoTaskHandle *handle, MeoOwner *environment, MeoTaskBody body,
                              size_t size, void (*drop)(void *)) {
    meo_co_checkpoint();
    meo_require_outside_atomic();
    if (meo_current->co.outcome || meo_active_runtime->coroutine_fatal) {
        fputs("MEO cannot launch during isolate unwind\n", stderr); meo_cleanup_and_exit();
    }
    meo_lock();
    if (meo_isolate_stopping()) { meo_unlock(); meo_co_unwind(MEO_CO_CANCELLED); }
    if (meo_isolate_count >= MEO_ISOLATE_LIMIT || meo_closing) {
        meo_unlock(); fputs("MEO isolate limit reached\n", stderr); meo_cleanup_and_exit();
    }
    ++meo_isolate_count;
    meo_unlock();
    MeoIsolate *job = calloc(1, sizeof(*job));
    MeoTask *proxy = job ? calloc(1, sizeof(*proxy)) : NULL;
    int no_memory = !proxy || (size && !(proxy->result = calloc(1, size)));
    if (no_memory) goto failed;
    job->runtime.trace_limits = meo_active_runtime->trace_limits;
    job->runtime.program_statics = &job->statics;
    job->parent = meo_isolate; job->proxy = proxy;
    job->root.body = body; job->root.result = proxy->result;
    job->root.environment.object = environment->object;
    proxy->drop = drop; proxy->child = job;
    meo_lock();
    if (meo_isolate_stopping()) { meo_unlock(); goto failed; }
    job->worker = meo_choose_worker_locked();
    if (!job->worker) { meo_unlock(); goto failed; }
    /* The prepared capture contains no managed references. Transfer it
       before enqueue; only the child may inspect or release its fields. */
    meo_disarm_owner(environment);
#ifdef MEO_RUNTIME_VALIDATE
    meo_debug_unregister_allocation(meo_allocation(environment->object));
#endif
    proxy->refs = 2; handle->task = proxy;
#ifdef MEO_DEBUG_TASKS
    job->root.debug_id = job->root.debug_isolate =
        proxy->debug_id = proxy->debug_isolate = meo_debug_task_id();
    job->root.debug_parent = proxy->debug_parent = meo_current->debug_id;
    meo_debug_link_task(proxy, 6);
#endif
    job->sibling = meo_isolate->children;
    meo_isolate->children = job;
    meo_notify_locked(job);
    meo_unlock();
    return;
failed:
    if (proxy) free(proxy->result);
    free(proxy); free(job);
    meo_lock(); --meo_isolate_count; meo_unlock();
    meo_co_checkpoint();
    if (no_memory) meo_out_of_memory("MEO isolate startup failed\n");
    fputs("MEO isolate startup failed\n", stderr); meo_cleanup_and_exit();
}
#ifdef MEO_ASYNC_OPERATIONS
#ifdef MEO_SOCKET_PROBE
static void meo_socket_install(void);
#endif
static void meo_io_install_builtins(void) {
    meo_io_install(&meo_io_native);
#ifdef MEO_ASYNC_LIBRARY
    meo_io_install(&meo_library_backend);
#endif
#ifdef MEO_ASYNC_STREAM
    meo_io_install(&meo_stream_backend);
#endif
#ifdef MEO_READINESS
    meo_io_install(&meo_ready_backend);
#endif
#if defined(MEO_RETAINED_CALLBACKS) || defined(MEO_CALLBACK_PROBE)
    meo_io_install(&meo_callback_backend);
#endif
#ifdef MEO_SOCKET_PROBE
    meo_socket_install();
#endif
}
#endif
static int meo_task_schedule(MeoTaskBody main_body) {
    if (!meo_configure_scheduler()) return EXIT_FAILURE;
    MeoIsolate main_job = {0};
    int status = EXIT_FAILURE;
    meo_worker_limit = MEO_WORKERS ? MEO_WORKERS : meo_cpu_count();
    if (meo_worker_limit > MEO_ISOLATE_LIMIT) meo_worker_limit = MEO_ISOLATE_LIMIT;
    meo_workers = calloc(meo_worker_limit, sizeof(*meo_workers));
    if (!meo_workers) { fputs("MEO worker pool allocation failed\n", stderr); return EXIT_FAILURE; }
#ifdef _WIN32
    meo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!meo_scheduler_stack) {
        free(meo_workers); fputs("MEO scheduler initialization failed\n", stderr); return EXIT_FAILURE;
    }
#endif
    meo_isolate_count = 1;
#if defined(MEO_ASYNC_OPERATIONS) && !defined(_WIN32) && !defined(__APPLE__)
    meo_init_condition();
#endif
#ifdef MEO_ASYNC_OPERATIONS
    meo_io_install_builtins();
#endif
    main_job.root.body = main_body; main_job.root.result = &status;
    uint64_t deadline = 0;
    int warned = 0;
    while (!meo_isolate_turn(&main_job)) {
        if (main_job.root.finished && !deadline) deadline = meo_deadline_after(MEO_SHUTDOWN_WARNING_MS);
        meo_lock();
#ifdef MEO_ASYNC_OPERATIONS
        for (;;) {
            uint64_t next = meo_io_deadline_locked();
            if (main_job.ready || main_job.queued) break;
            if (!deadline || warned || next < deadline) { meo_io_sleep_locked(next); continue; }
#else
        while (!main_job.ready && !main_job.queued) {
            if (!deadline || warned) { meo_wait(); continue; }
#endif
            uint64_t now = meo_millis();
            if (now < deadline) { meo_wait_ms(deadline - now); continue; }
            warned = 1;
            meo_unlock();
            fputs("MEO still waiting for isolate shutdown\n", stderr);
            meo_lock();
#ifdef MEO_ASYNC_OPERATIONS
            meo_io_report_locked();
#endif
        }
        main_job.queued = 0;
        meo_unlock();
    }
    meo_lock(); meo_closing = 1; meo_signal(); meo_unlock();
#ifdef MEO_ASYNC_OPERATIONS
    meo_io_stop_backends();
    meo_io_drain_backends();
    meo_lock(); meo_io_drained = 1; meo_signal(); meo_unlock();
#endif
    for (unsigned i = 0; i < meo_worker_count; ++i) {
#ifdef _WIN32
        if (WaitForSingleObject(meo_workers[i].thread, INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(meo_workers[i].thread)) abort();
#else
        if (pthread_join(meo_workers[i].thread, NULL)) abort();
#endif
    }
#ifdef MEO_READINESS
    meo_ready_cleanup_all();
#endif
    if (meo_isolate_count != 1 || meo_process_stacks || meo_process_charge_kib) abort();
    free(meo_workers); meo_isolate = NULL;
#ifdef MEO_ASYNC_OPERATIONS
    if (meo_io_waits || meo_io_pending || meo_io_heap.bytes || meo_io_requests || meo_io_buffer_bytes) abort();
#if !defined(_WIN32) && !defined(__APPLE__)
    if (pthread_cond_destroy(&meo_pool_condition)) abort();
#endif
#endif
#ifdef MEO_CHANNELS
    if (meo_channels || meo_channel_heap.bytes) abort();
#endif
    if (meo_process_heap.bytes || meo_main_heap.bytes) abort();
#ifdef _WIN32
    if (!ConvertFiberToThread()) { fputs("MEO scheduler shutdown failed\n", stderr); return EXIT_FAILURE; }
#endif
    return meo_active_runtime->coroutine_fatal ? EXIT_FAILURE : status;
}
