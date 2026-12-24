static void vo_isolate_cancel(VoTask *proxy) {
    VoIsolate *child = proxy->child;
    vo_lock();
    int pending = !child->done;
    if (pending) {
        __atomic_store_n(&child->stop, 1, __ATOMIC_RELEASE);
        vo_notify_locked(child);
    }
    vo_unlock();
    if (pending) {
        proxy->co.cancel_requested = 1;
        vo_task_wake(proxy, 1);
    }
}
static void vo_collect_children(VoIsolate *job) {
    VoIsolate **link = &job->children;
    while (*link) {
        VoIsolate *child = *link;
        VoTask *proxy = child->proxy;
        vo_lock();
        int done = child->done;
        vo_unlock();
        if (!done) {
            if (job->drained || vo_isolate_stopping() || vo_active_runtime->coroutine_fatal)
                vo_task_cancel(proxy);
            link = &child->sibling;
            continue;
        }
        *link = child->sibling;
        proxy->child = NULL;
        proxy->finished = 1;
        vo_task_wake(proxy, proxy->co.cancel_requested);
        vo_task_release(&proxy);
        free(child);
        vo_lock(); --vo_isolate_count; vo_unlock();
    }
}
static int vo_isolate_turn(VoIsolate *job) {
    vo_isolate = job;
    vo_heap = job->proxy ? &job->proxy->child_heap : &vo_main_heap;
    vo_active_runtime = job->parent ? &job->runtime : &vo_default_runtime;
    vo_ready = job->ready; vo_tail = job->tail;
    VoTask *root = &job->root;
    if (!job->started) {
        job->started = 1;
        if (job->parent) {
#ifdef VO4_RUNTIME_VALIDATE
            vo_debug_register_allocation(vo_allocation(root->environment.object));
#endif
            vo_track_static_owner(&root->environment, root->environment.object);
        }
        if (vo_isolate_stopping() || vo_active_runtime->coroutine_fatal) root->finished = 1;
        else if (!vo_reserve_emergency_awaits() || !vo_stack_init(root, "VO4 isolate stack allocation failed\n")) {
            vo_active_runtime->coroutine_fatal = root->finished = 1;
        } else {
            if (!vo_co_init(&root->co)) abort();
            root->co.retain_error = job->parent != NULL;
            vo_task_queue(root, 0);
        }
    }
    vo_collect_children(job);
#ifdef VO4_ASYNC_OPERATIONS
    vo_io_collect();
#endif
#ifdef VO4_CHANNELS
    vo_channel_collect();
#endif
    if (vo_isolate_stopping())
        for (VoCoroutineState *co = vo_active_runtime->coroutines; co; co = co->next)
            vo_task_cancel((VoTask *)co);
    if (vo_ready) vo_task_dispatch(root);
    if (!job->parent && (root->finished || vo_active_runtime->coroutine_fatal) && !vo_isolate_stopping()) {
        vo_lock();
        __atomic_store_n(&vo_shutdown_requested, 1, __ATOMIC_RELEASE);
        vo_signal(); vo_unlock();
    }
    job->ready = vo_ready; job->tail = vo_tail;
    if (!root->finished || vo_live_stacks) return 0;
    if (!job->drained) {
        job->drained = 1;
        if (job->proxy) {
            /* A sibling can fail fatally while the root error is retained. */
            if (vo_active_runtime->coroutine_fatal)
                snprintf(job->proxy->failure, sizeof(job->proxy->failure), "fatal runtime failure");
            else if (root->co.error)
                snprintf(job->proxy->failure, sizeof(job->proxy->failure), "%s at %s:%d",
                         root->co.error->name, root->co.error->path, root->co.error->line);
        }
        vo_exception_record_drop(&root->co.error);
        for (VoIsolate *child = job->children; child; child = child->sibling)
            vo_task_cancel(child->proxy);
    }
    if (job->children) return 0;
    if (vo_active_runtime->stack_charge_kib) abort();
    if (!vo_static_cleanup_done && !vo_co_shutdown()) abort();
#ifdef VO4_ASYNC_OPERATIONS
    /* A detached handle still needs this worker for its final release. */
    vo_lock();
    int retiring = job->retiring != 0;
    if (!retiring) vo_io_detach_budget_locked(job);
    vo_unlock();
    if (retiring) return 0;
#endif
    vo_release_emergency_awaits();
    return 1;
}
#ifdef _WIN32
static DWORD WINAPI vo_worker_run(void *arg) {
    vo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
#else
static void *vo_worker_run(void *arg) {
#endif
    VoWorker *worker = arg;
    vo_lock();
    for (;;) {
#ifdef VO4_ASYNC_OPERATIONS
        for (;;) {
            uint64_t next = vo_io_deadline_locked();
            if (worker->head || vo_closing) break;
            vo_io_sleep_locked(next);
        }
#else
        while (!worker->head && !vo_closing) vo_wait();
#endif
        if (!worker->head) break;
        VoIsolate *job = worker->head;
        worker->head = job->next; job->next = NULL;
        if (!worker->head) worker->tail = NULL;
        job->queued = 0;
        vo_unlock();
#ifdef _WIN32
        if (!vo_scheduler_stack) {
            job->runtime.coroutine_fatal = 1;
            fputs("VO4 worker fiber initialization failed\n", stderr);
        }
#endif
        int done = vo_isolate_turn(job);
        vo_active_runtime = &vo_default_runtime; vo_isolate = NULL; vo_heap = &vo_main_heap;
        vo_lock();
        if (done) {
            if (job->queued) {
                VoIsolate **link = &worker->head, *prev = NULL;
                while (*link != job) { prev = *link; link = &prev->next; }
                *link = job->next;
                if (worker->tail == job) worker->tail = prev;
            }
            job->done = 1;
            vo_notify_locked(job->parent);
        } else if (job->ready) vo_notify_locked(job);
    }
#ifdef VO4_ASYNC_OPERATIONS
    if (worker == vo_workers && (vo_io_last_backend || vo_io_monitor_required)) vo_io_monitor_locked();
#endif
    vo_unlock();
#ifdef _WIN32
    if (vo_scheduler_stack && !ConvertFiberToThread()) abort();
#endif
    return 0;
}
static VoWorker *vo_choose_worker_locked(void) {
    if (vo_worker_count == vo_worker_limit) return &vo_workers[vo_next_worker++ % vo_worker_count];
    VoWorker *worker = &vo_workers[vo_worker_count];
#ifdef _WIN32
    worker->thread = CreateThread(NULL, 0, vo_worker_run, worker, 0, NULL);
    if (!worker->thread) return NULL;
#else
    if (pthread_create(&worker->thread, NULL, vo_worker_run, worker)) return NULL;
#endif
    ++vo_worker_count;
    return worker;
}
static void vo_isolate_launch(VoTaskHandle *handle, VoOwner *environment, VoTaskBody body,
                              size_t size, void (*drop)(void *)) {
    vo_co_checkpoint();
    vo_require_outside_atomic();
    if (vo_current->co.outcome || vo_active_runtime->coroutine_fatal) {
        fputs("VO4 cannot launch during isolate unwind\n", stderr); vo_cleanup_and_exit();
    }
    vo_lock();
    if (vo_isolate_stopping()) { vo_unlock(); vo_co_unwind(VO_CO_CANCELLED); }
    if (vo_isolate_count >= VO4_ISOLATE_LIMIT || vo_closing) {
        vo_unlock(); fputs("VO4 isolate limit reached\n", stderr); vo_cleanup_and_exit();
    }
    ++vo_isolate_count;
    vo_unlock();
    VoIsolate *job = calloc(1, sizeof(*job));
    VoTask *proxy = job ? calloc(1, sizeof(*proxy)) : NULL;
    int no_memory = !proxy || (size && !(proxy->result = calloc(1, size)));
    if (no_memory) goto failed;
    job->runtime.trace_limits = vo_active_runtime->trace_limits;
    job->runtime.program_statics = &job->statics;
    job->parent = vo_isolate; job->proxy = proxy;
    job->root.body = body; job->root.result = proxy->result;
    job->root.environment.object = environment->object;
    proxy->drop = drop; proxy->child = job;
    vo_lock();
    if (vo_isolate_stopping()) { vo_unlock(); goto failed; }
    job->worker = vo_choose_worker_locked();
    if (!job->worker) { vo_unlock(); goto failed; }
    /* The prepared capture contains no managed references. Transfer it
       before enqueue; only the child may inspect or release its fields. */
    vo_disarm_owner(environment);
#ifdef VO4_RUNTIME_VALIDATE
    vo_debug_unregister_allocation(vo_allocation(environment->object));
#endif
    proxy->refs = 2; handle->task = proxy;
    job->sibling = vo_isolate->children;
    vo_isolate->children = job;
    vo_notify_locked(job);
    vo_unlock();
    return;
failed:
    if (proxy) free(proxy->result);
    free(proxy); free(job);
    vo_lock(); --vo_isolate_count; vo_unlock();
    vo_co_checkpoint();
    if (no_memory) vo_out_of_memory("VO4 isolate startup failed\n");
    fputs("VO4 isolate startup failed\n", stderr); vo_cleanup_and_exit();
}
#ifdef VO4_ASYNC_OPERATIONS
#ifdef VO4_SOCKET_PROBE
static void vo_socket_install(void);
#endif
static void vo_io_install_builtins(void) {
    vo_io_install(&vo_io_native);
#ifdef VO4_ASYNC_LIBRARY
    vo_io_install(&vo_library_backend);
#endif
#ifdef VO4_ASYNC_STREAM
    vo_io_install(&vo_stream_backend);
#endif
#ifdef VO4_READINESS
    vo_io_install(&vo_ready_backend);
#endif
#if defined(VO4_RETAINED_CALLBACKS) || defined(VO4_CALLBACK_PROBE)
    vo_io_install(&vo_callback_backend);
#endif
#ifdef VO4_SOCKET_PROBE
    vo_socket_install();
#endif
}
#endif
static int vo_task_schedule(VoTaskBody main_body) {
    if (!vo_configure_scheduler()) return EXIT_FAILURE;
    VoIsolate main_job = {0};
    int status = EXIT_FAILURE;
    vo_worker_limit = VO4_WORKERS ? VO4_WORKERS : vo_cpu_count();
    if (vo_worker_limit > VO4_ISOLATE_LIMIT) vo_worker_limit = VO4_ISOLATE_LIMIT;
    vo_workers = calloc(vo_worker_limit, sizeof(*vo_workers));
    if (!vo_workers) { fputs("VO4 worker pool allocation failed\n", stderr); return EXIT_FAILURE; }
#ifdef _WIN32
    vo_scheduler_stack = ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH);
    if (!vo_scheduler_stack) {
        free(vo_workers); fputs("VO4 scheduler initialization failed\n", stderr); return EXIT_FAILURE;
    }
#endif
    vo_isolate_count = 1;
#if defined(VO4_ASYNC_OPERATIONS) && !defined(_WIN32) && !defined(__APPLE__)
    vo_init_condition();
#endif
#ifdef VO4_ASYNC_OPERATIONS
    vo_io_install_builtins();
#endif
    main_job.root.body = main_body; main_job.root.result = &status;
    uint64_t deadline = 0;
    int warned = 0;
    while (!vo_isolate_turn(&main_job)) {
        if (main_job.root.finished && !deadline) deadline = vo_deadline_after(VO4_SHUTDOWN_WARNING_MS);
        vo_lock();
#ifdef VO4_ASYNC_OPERATIONS
        for (;;) {
            uint64_t next = vo_io_deadline_locked();
            if (main_job.ready || main_job.queued) break;
            if (!deadline || warned || next < deadline) { vo_io_sleep_locked(next); continue; }
#else
        while (!main_job.ready && !main_job.queued) {
            if (!deadline || warned) { vo_wait(); continue; }
#endif
            uint64_t now = vo_millis();
            if (now < deadline) { vo_wait_ms(deadline - now); continue; }
            warned = 1;
            vo_unlock();
            fputs("VO4 still waiting for isolate shutdown\n", stderr);
            vo_lock();
#ifdef VO4_ASYNC_OPERATIONS
            vo_io_report_locked();
#endif
        }
        main_job.queued = 0;
        vo_unlock();
    }
    vo_lock(); vo_closing = 1; vo_signal(); vo_unlock();
#ifdef VO4_ASYNC_OPERATIONS
    vo_io_stop_backends();
    vo_io_drain_backends();
    vo_lock(); vo_io_drained = 1; vo_signal(); vo_unlock();
#endif
    for (unsigned i = 0; i < vo_worker_count; ++i) {
#ifdef _WIN32
        if (WaitForSingleObject(vo_workers[i].thread, INFINITE) != WAIT_OBJECT_0 ||
            !CloseHandle(vo_workers[i].thread)) abort();
#else
        if (pthread_join(vo_workers[i].thread, NULL)) abort();
#endif
    }
#ifdef VO4_READINESS
    vo_ready_cleanup_all();
#endif
    if (vo_isolate_count != 1 || vo_process_stacks || vo_process_charge_kib) abort();
    free(vo_workers); vo_isolate = NULL;
#ifdef VO4_ASYNC_OPERATIONS
    if (vo_io_waits || vo_io_pending || vo_io_heap.bytes || vo_io_requests || vo_io_buffer_bytes) abort();
#if !defined(_WIN32) && !defined(__APPLE__)
    if (pthread_cond_destroy(&vo_pool_condition)) abort();
#endif
#endif
#ifdef VO4_CHANNELS
    if (vo_channels || vo_channel_heap.bytes) abort();
#endif
    if (vo_process_heap.bytes || vo_main_heap.bytes) abort();
#ifdef _WIN32
    if (!ConvertFiberToThread()) { fputs("VO4 scheduler shutdown failed\n", stderr); return EXIT_FAILURE; }
#endif
    return vo_active_runtime->coroutine_fatal ? EXIT_FAILURE : status;
}
