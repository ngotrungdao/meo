#ifndef MEO_SOCKET_PILOT_H
#define MEO_SOCKET_PILOT_H

/* Internal connected-pair pilot. The caller owns the sockets until join.
   One stable native slot per direction; never publish a task-stack address. */
#ifdef _WIN32
typedef SOCKET MeoSocket;
static HANDLE meo_port;
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
static int meo_stop_fd = -1;
#else
#include <sys/event.h>
#endif
typedef int MeoSocket;
static int meo_port = -1;
#endif

typedef struct {
    MeoSocket socket;
    uint64_t id;
    unsigned char *data;
    size_t length, used, slice;
    int writing, cancelled;
#ifdef _WIN32
    OVERLAPPED overlapped;
#endif
} MeoSocketSlot;

static MeoSocketSlot meo_socket_slots[2];
static MeoThread meo_socket_thread;
static int meo_socket_started;
static void meo_socket_cancel(void *context, uint64_t id);
static void meo_socket_drain(void *context) {
    (void)context;
    meo_probe_socket_shutdown();
}
static MeoIoBackend meo_socket_backend = {
    .name = "loopback", .mode = MEO_IO_COMPLETION, .limit = MEO_IO_REQUESTS,
    .cancel = meo_socket_cancel, .drain = meo_socket_drain
};
static void meo_socket_install(void) {
    meo_io_install(&meo_socket_backend);
}
enum { MEO_SOCKET_CAPACITY = 65536 };

static size_t meo_socket_request(MeoSocketSlot *slot) {
    size_t left = slot->length - slot->used;
    return left < slot->slice ? left : slot->slice;
}

#ifdef _WIN32
static int meo_socket_issue(MeoSocketSlot *slot) {
    WSABUF buffer = {(ULONG)meo_socket_request(slot), (char *)slot->data + slot->used};
    DWORD flags = 0;
    memset(&slot->overlapped, 0, sizeof(slot->overlapped));
    int rc = slot->writing ?
        WSASend(slot->socket, &buffer, 1, NULL, 0, &slot->overlapped, NULL) :
        WSARecv(slot->socket, &buffer, 1, NULL, &flags, &slot->overlapped, NULL);
    /* Synchronous success also posts a completion packet. */
    return !rc || WSAGetLastError() == WSA_IO_PENDING;
}
#else
static int meo_socket_watch(MeoSocketSlot *slot, int add) {
    int rc;
    do {
#ifdef __linux__
        struct epoll_event event = {0};
        event.events = slot->writing ? EPOLLOUT : EPOLLIN;
        event.data.u64 = slot->id;
        rc = epoll_ctl(meo_port, add ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, slot->socket, &event);
#else
        struct kevent event;
        EV_SET(&event, slot->socket, slot->writing ? EVFILT_WRITE : EVFILT_READ,
               add ? EV_ADD : EV_DELETE, 0, 0, (void *)(uintptr_t)slot->id);
        rc = kevent(meo_port, &event, 1, NULL, 0, NULL);
#endif
    } while (rc < 0 && errno == EINTR);
    return rc == 0;
}
#endif

/* Called with the pool lock. Release it before publishing into the shared
   operation registry; the slot can be reused only after native access ends. */
static void meo_socket_complete(MeoSocketSlot *slot, int failed) {
#ifndef _WIN32
    if (!meo_socket_watch(slot, 0)) abort();
#endif
    uint64_t id = slot->id;
    size_t received = slot->writing ? 0 : slot->used;
    slot->id = 0;
    slot->data = NULL;
    meo_signal();
    meo_unlock();
    meo_io_complete(&meo_socket_backend, id, received, failed);
}

#ifdef _WIN32
static DWORD WINAPI meo_socket_run(void *unused) {
#else
static void *meo_socket_run(void *unused) {
#endif
    (void)unused;
    for (;;) {
#ifdef _WIN32
        DWORD count = 0;
        ULONG_PTR key;
        OVERLAPPED *packet = NULL;
        BOOL ok = GetQueuedCompletionStatus(meo_port, &count, &key, &packet, INFINITE);
        if (!packet) {
            if (!ok) abort();
            break;
        }
        meo_lock();
        MeoSocketSlot *slot = (MeoSocketSlot *)key;
        if (!slot->id || packet != &slot->overlapped) abort();
        if (!ok || slot->cancelled) { meo_socket_complete(slot, 1); continue; }
#else
#ifdef __linux__
        struct epoll_event event;
        int rc = epoll_wait(meo_port, &event, 1, -1);
#else
        struct kevent event;
        int rc = kevent(meo_port, NULL, 0, &event, 1, NULL);
#endif
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1) abort();
#ifdef __linux__
        uint64_t id = event.data.u64;
#else
        uint64_t id = (uintptr_t)event.udata;
#endif
        if (!id) break;
        meo_lock();
        MeoSocketSlot *slot = &meo_socket_slots[0];
        if (slot->id != id) slot = &meo_socket_slots[1];
        if (slot->id != id) { meo_unlock(); continue; }
        unsigned char *data = slot->data + slot->used;
        size_t request = meo_socket_request(slot);
        ssize_t count = slot->writing ? send(slot->socket, data, request, MSG_NOSIGNAL) :
                                        recv(slot->socket, data, request, 0);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                meo_unlock();
                continue;
            }
            meo_socket_complete(slot, 1);
            continue;
        }
#endif
        slot->used += (size_t)count;
        if (!count || slot->used == slot->length) {
            meo_socket_complete(slot, !count && slot->writing);
            continue;
        }
#ifdef _WIN32
        if (!meo_socket_issue(slot)) { meo_socket_complete(slot, 1); continue; }
#endif
        meo_unlock();
    }
    return 0;
}

static void meo_socket_port_close(void) {
#ifdef _WIN32
    if (meo_port && !CloseHandle(meo_port)) abort();
    meo_port = NULL;
#else
#ifdef __linux__
    if (meo_stop_fd >= 0 && close(meo_stop_fd)) abort();
    meo_stop_fd = -1;
#endif
    if (meo_port >= 0 && close(meo_port)) abort();
    meo_port = -1;
#endif
}

static int meo_socket_start(MeoSocket reader, MeoSocket writer) {
    meo_socket_slots[0].socket = reader;
    meo_socket_slots[1].socket = writer;
    meo_socket_slots[1].writing = 1;
#ifdef _WIN32
    meo_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    if (!meo_port) return 0;
    for (int i = 0; i < 2; ++i) {
        MeoSocketSlot *slot = &meo_socket_slots[i];
        if (!CreateIoCompletionPort((HANDLE)slot->socket, meo_port, (ULONG_PTR)slot, 0)) goto failed;
    }
    meo_socket_thread = CreateThread(NULL, 0, meo_socket_run, NULL, 0, NULL);
    if (!meo_socket_thread) goto failed;
#else
    for (int i = 0; i < 2; ++i) {
        int fd = meo_socket_slots[i].socket;
        int flags = fcntl(fd, F_GETFL);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK)) return 0;
    }
#ifdef __linux__
    meo_port = epoll_create1(EPOLL_CLOEXEC);
    meo_stop_fd = eventfd(0, EFD_CLOEXEC);
    struct epoll_event stop = {.events = EPOLLIN};
    if (meo_port < 0 || meo_stop_fd < 0 || epoll_ctl(meo_port, EPOLL_CTL_ADD, meo_stop_fd, &stop)) goto failed;
#else
    meo_port = kqueue();
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (meo_port < 0 || kevent(meo_port, &stop, 1, NULL, 0, NULL)) goto failed;
#endif
    if (pthread_create(&meo_socket_thread, NULL, meo_socket_run, NULL)) goto failed;
#endif
    meo_socket_started = 1;
    return 1;
failed:
    meo_socket_port_close();
    return 0;
}

static void meo_socket_cancel(void *context, uint64_t id) {
    (void)context;
    meo_lock();
    for (int i = 0; i < 2; ++i) {
        MeoSocketSlot *slot = &meo_socket_slots[i];
        if (slot->id != id) continue;
#ifdef _WIN32
        slot->cancelled = 1;
        if (!CancelIoEx((HANDLE)slot->socket, &slot->overlapped) && GetLastError() != ERROR_NOT_FOUND)
            abort();
#else
        meo_socket_complete(slot, 1);
        return;
#endif
    }
    meo_unlock();
}

typedef enum { MEO_SOCKET_SUBMITTED, MEO_SOCKET_BUSY, MEO_SOCKET_ERROR } MeoSocketStatus;

static MeoSocketStatus meo_socket_submit(const void *source, size_t length, size_t slice,
                                       uint64_t *id, MeoOwner *guard) {
    if (!length || !slice || length > MEO_SOCKET_CAPACITY) return MEO_SOCKET_ERROR;
    MeoSocketSlot *slot = &meo_socket_slots[source != NULL];
    unsigned char *data;
    *id = meo_io_start(&meo_socket_backend, length, &data);
    if (!*id) return MEO_SOCKET_BUSY;
    meo_track_value(guard, id, meo_io_cancel, NULL);
    if (source && !meo_io_copy(data, length, source, length)) abort();
    meo_lock();
    int busy = slot->id != 0;
    if (!busy) {
        slot->id = *id;
        slot->data = data;
        slot->length = length;
        slot->slice = slice;
        slot->used = slot->cancelled = 0;
#ifdef _WIN32
        int issued = meo_socket_issue(slot);
#else
        int issued = meo_socket_watch(slot, 1);
#endif
        if (issued) { meo_unlock(); return MEO_SOCKET_SUBMITTED; }
        slot->id = 0;
        slot->data = NULL;
    }
    meo_unlock();
    meo_io_abandon(*id);
    meo_disarm_owner(guard);
    return busy ? MEO_SOCKET_BUSY : MEO_SOCKET_ERROR;
}

static void meo_socket_join(void) {
    if (!meo_socket_started) return;
    meo_lock();
    while (meo_socket_slots[0].id || meo_socket_slots[1].id) meo_wait();
    meo_unlock();
#ifdef _WIN32
    if (!PostQueuedCompletionStatus(meo_port, 0, 0, NULL) ||
        WaitForSingleObject(meo_socket_thread, INFINITE) != WAIT_OBJECT_0 ||
        !CloseHandle(meo_socket_thread)) abort();
#else
#ifdef __linux__
    if (eventfd_write(meo_stop_fd, 1)) abort();
#else
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    if (kevent(meo_port, &stop, 1, NULL, 0, NULL)) abort();
#endif
    if (pthread_join(meo_socket_thread, NULL)) abort();
#endif
    meo_socket_port_close();
    meo_socket_started = 0;
}

#endif
