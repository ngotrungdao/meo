/* Inject an OS close error and callbacks that overwrite errno. */
#define main sample_main
#include "program.c"
#undef main
#include <assert.h>
#include <limits.h>

static int calls;
static void dirty_release(void *handle) {
    assert(handle == &calls);
    ++calls;
    errno = EIO;
}
static int64_t dirty_status(void *handle) {
    dirty_release(handle);
    return -7;
}

static int retired;
static pthread_t owner_thread;
static void retire_handle(void *handle) {
    assert(handle == &retired && pthread_equal(owner_thread, pthread_self()));
    vo_lock();
    ++retired;
    vo_unlock();
}
typedef struct { uint64_t id; unsigned char *buffer; } Request;
static void *finish_request(void *arg) {
    Request *request = arg;
    request->buffer[0] = 1;
    vo_io_finish(request->id, 1, 0);
    return NULL;
}
static void check_native_retirement(void) {
    owner_thread = pthread_self();
    vo_current = &vo_isolate->root;
    for (int i = 0; i < 512; ++i) {
        VoNativeResource *resource = calloc(1, sizeof(*resource));
        assert(resource);
        resource->release = retire_handle;
        vo_native_resource_acquire(resource, &retired);
        Request request;
        void *handle;
        request.id = vo_native_resource_begin_io(resource, 1, &request.buffer, &handle);
        assert(request.id && handle == &retired);
        pthread_t backend;
        assert(!pthread_create(&backend, NULL, finish_request, &request));
        uint64_t guard = request.id;
        if (i % 2) vo_io_cancel(&guard);
        vo_native_resource_close(resource);
        free(resource);
        assert(!pthread_join(backend, NULL));
        vo_io_cancel(&guard);
        vo_io_drain_releases();
        assert(retired == i + 1 && !vo_isolate->retiring);
        assert(vo_io_finish(request.id, 1, 0) == VO_IO_STALE);
        assert(!vo_io_pending && !vo_io_requests && !vo_io_buffer_bytes);
    }
    vo_current = NULL;
}

static void check_socket_retirement(void) {
    static VoIsolate owner, foreign;
#ifndef __APPLE__
    vo_init_condition();
#endif
    vo_isolate = &owner;
    vo_io_install_builtins();
    check_native_retirement();
    for (int i = 0; i < 1024; ++i) {
        int pair[2];
        assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
        VoReady *socket = calloc(1, sizeof(*socket));
        assert(socket);
        socket->provider = &voNet;
        socket->handle = pair[0];
        socket->isolate = &owner;
        assert(!vo_tcp_setup(&pair[0]).operation);
        VoOwner guard, other;
        VoReadyWatch watch, rejected;
        vo_isolate = &foreign;
        assert(vo_ready_watch(&rejected, &other, socket, VO_TCP_READ) == VO_TCP_CLOSED);
        assert(vo_ready_close(socket).operation && socket->handle == pair[0]);
        vo_isolate = &owner;
        assert(!vo_ready_watch(&watch, &guard, socket, VO_TCP_READ));
        assert(vo_io_finish(watch.interest.id, 0, 0) == VO_IO_STALE);
        if (i % 2) assert(write(pair[1], "a", 1) == 1);
        assert(!vo_ready_close(socket).operation);
        assert(!vo_ready_close(socket).operation);
        assert(vo_ready_watch(&rejected, &other, socket, VO_TCP_READ) == VO_TCP_CLOSED);
        vo_ready_release((VoObject *)socket);
        free(socket);
        assert(!watch.owner && vo_tcp_live == 1 && fcntl(pair[0], F_GETFD) >= 0);
        vo_release_owner();
        assert(!vo_tcp_live && fcntl(pair[0], F_GETFD) == -1 && errno == EBADF);
        assert(vo_io_complete(&vo_ready_backend, watch.interest.id, 0, 0) == VO_IO_STALE);
        assert(!close(pair[1]));
    }
    vo_lock();
    vo_io_detach_budget_locked(&owner);
    vo_unlock();
    vo_io_stop_backends();
    vo_io_drain_backends();
    assert(!vo_io_pending && !vo_io_heap.bytes);
    vo_isolate = NULL;
#ifndef __APPLE__
    assert(!pthread_cond_destroy(&vo_pool_condition));
#endif
}

int main(void) {
    check_socket_retirement();
    VoReady socket = {.provider = &voNet};
    socket.handle = INT_MAX;
    vo_tcp_acquire();
    VoTcpResult result = vo_ready_close(&socket);
    assert(result.operation && result.code == EBADF);
    assert(!vo_tcp_live && socket.handle == UINTPTR_MAX);
    assert(!vo_ready_close(&socket).operation);

    socket.handle = INT_MAX;
    vo_tcp_acquire();
    errno = ERANGE;
    vo_ready_release((VoObject *)&socket);
    assert(!vo_tcp_live && errno == ERANGE);
    vo_ready_release((VoObject *)&socket);

    VoNativeResource resource = {0};
    resource.release = dirty_release;
    resource.handle = &calls;
    vo_native_resource_release((VoObject *)&resource);
    assert(calls == 1 && errno == ERANGE && !resource.handle);
    resource.release = NULL;
    resource.release_status = dirty_status;
    resource.handle = &calls;
    vo_native_resource_release((VoObject *)&resource);
    vo_native_resource_release((VoObject *)&resource);
    assert(calls == 2 && errno == ERANGE && !resource.handle);
    return 0;
}
