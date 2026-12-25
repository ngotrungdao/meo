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
    meo_lock();
    ++retired;
    meo_unlock();
}
typedef struct { uint64_t id; unsigned char *buffer; } Request;
static void *finish_request(void *arg) {
    Request *request = arg;
    request->buffer[0] = 1;
    meo_io_finish(request->id, 1, 0);
    return NULL;
}
static void check_native_retirement(void) {
    owner_thread = pthread_self();
    meo_current = &meo_isolate->root;
    for (int i = 0; i < 512; ++i) {
        MeoNativeResource *resource = calloc(1, sizeof(*resource));
        assert(resource);
        resource->release = retire_handle;
        meo_native_resource_acquire(resource, &retired);
        Request request;
        void *handle;
        request.id = meo_native_resource_begin_io(resource, 1, &request.buffer, &handle);
        assert(request.id && handle == &retired);
        pthread_t backend;
        assert(!pthread_create(&backend, NULL, finish_request, &request));
        uint64_t guard = request.id;
        if (i % 2) meo_io_cancel(&guard);
        meo_native_resource_close(resource);
        free(resource);
        assert(!pthread_join(backend, NULL));
        meo_io_cancel(&guard);
        meo_io_drain_releases();
        assert(retired == i + 1 && !meo_isolate->retiring);
        assert(meo_io_finish(request.id, 1, 0) == MEO_IO_STALE);
        assert(!meo_io_pending && !meo_io_requests && !meo_io_buffer_bytes);
    }
    meo_current = NULL;
}

static void check_socket_retirement(void) {
    static MeoIsolate owner, foreign;
#ifndef __APPLE__
    meo_init_condition();
#endif
    meo_isolate = &owner;
    meo_io_install_builtins();
    check_native_retirement();
    for (int i = 0; i < 1024; ++i) {
        int pair[2];
        assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
        MeoReady *socket = calloc(1, sizeof(*socket));
        assert(socket);
        socket->provider = &meoNet;
        socket->handle = pair[0];
        socket->isolate = &owner;
        assert(!meo_tcp_setup(&pair[0]).operation);
        MeoOwner guard, other;
        MeoReadyWatch watch, rejected;
        meo_isolate = &foreign;
        assert(meo_ready_watch(&rejected, &other, socket, MEO_TCP_READ) == MEO_TCP_CLOSED);
        assert(meo_ready_close(socket).operation && socket->handle == pair[0]);
        meo_isolate = &owner;
        assert(!meo_ready_watch(&watch, &guard, socket, MEO_TCP_READ));
        assert(meo_io_finish(watch.interest.id, 0, 0) == MEO_IO_STALE);
        if (i % 2) assert(write(pair[1], "a", 1) == 1);
        assert(!meo_ready_close(socket).operation);
        assert(!meo_ready_close(socket).operation);
        assert(meo_ready_watch(&rejected, &other, socket, MEO_TCP_READ) == MEO_TCP_CLOSED);
        meo_ready_release((MeoObject *)socket);
        free(socket);
        assert(!watch.owner && meo_tcp_live == 1 && fcntl(pair[0], F_GETFD) >= 0);
        meo_release_owner();
        assert(!meo_tcp_live && fcntl(pair[0], F_GETFD) == -1 && errno == EBADF);
        assert(meo_io_complete(&meo_ready_backend, watch.interest.id, 0, 0) == MEO_IO_STALE);
        assert(!close(pair[1]));
    }
    meo_lock();
    meo_io_detach_budget_locked(&owner);
    meo_unlock();
    meo_io_stop_backends();
    meo_io_drain_backends();
    assert(!meo_io_pending && !meo_io_heap.bytes);
    meo_isolate = NULL;
#ifndef __APPLE__
    assert(!pthread_cond_destroy(&meo_pool_condition));
#endif
}

int main(void) {
    check_socket_retirement();
    MeoReady socket = {.provider = &meoNet};
    socket.handle = INT_MAX;
    meo_tcp_acquire();
    MeoTcpResult result = meo_ready_close(&socket);
    assert(result.operation && result.code == EBADF);
    assert(!meo_tcp_live && socket.handle == UINTPTR_MAX);
    assert(!meo_ready_close(&socket).operation);

    socket.handle = INT_MAX;
    meo_tcp_acquire();
    errno = ERANGE;
    meo_ready_release((MeoObject *)&socket);
    assert(!meo_tcp_live && errno == ERANGE);
    meo_ready_release((MeoObject *)&socket);

    MeoNativeResource resource = {0};
    resource.release = dirty_release;
    resource.handle = &calls;
    meo_native_resource_release((MeoObject *)&resource);
    assert(calls == 1 && errno == ERANGE && !resource.handle);
    resource.release = NULL;
    resource.release_status = dirty_status;
    resource.handle = &calls;
    meo_native_resource_release((MeoObject *)&resource);
    meo_native_resource_release((MeoObject *)&resource);
    assert(calls == 2 && errno == ERANGE && !resource.handle);
    return 0;
}
