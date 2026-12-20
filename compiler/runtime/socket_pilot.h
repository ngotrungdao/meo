#ifndef VO4_SOCKET_PILOT_H
#define VO4_SOCKET_PILOT_H

/* Internal connected-pair pilot. The caller owns the sockets until join.
   One stable native slot per direction; never publish a task-stack address. */
#ifdef _WIN32
typedef SOCKET VoSocket;
static HANDLE vo_port;
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
static int vo_stop_fd = -1;
#else
#include <sys/event.h>
#endif
typedef int VoSocket;
static int vo_port = -1;
#endif

typedef struct {
    VoSocket socket;
    uint64_t id;
    unsigned char *data;
    size_t length, used, slice;
    int writing, cancelled;
#ifdef _WIN32
    OVERLAPPED overlapped;
#endif
} VoSocketSlot;

static VoSocketSlot vo_socket_slots[2];
static VoThread vo_socket_thread;
static int vo_socket_started;
enum { VO_SOCKET_CAPACITY = 65536 };

static size_t vo_socket_request(VoSocketSlot *slot) {
    size_t left = slot->length - slot->used;
    return left < slot->slice ? left : slot->slice;
}

#ifdef _WIN32
static int vo_socket_issue(VoSocketSlot *slot) {
    WSABUF buffer = {(ULONG)vo_socket_request(slot), (char *)slot->data + slot->used};
    DWORD flags = 0;
    memset(&slot->overlapped, 0, sizeof(slot->overlapped));
    int rc = slot->writing ?
        WSASend(slot->socket, &buffer, 1, NULL, 0, &slot->overlapped, NULL) :
        WSARecv(slot->socket, &buffer, 1, NULL, &flags, &slot->overlapped, NULL);
    /* Synchronous success also posts a completion packet. */
    return !rc || WSAGetLastError() == WSA_IO_PENDING;
}
#else
static int vo_socket_watch(VoSocketSlot *slot, int add) {
    int rc;
    do {
#ifdef __linux__
        struct epoll_event event = {0};
        event.events = slot->writing ? EPOLLOUT : EPOLLIN;
        event.data.u64 = slot->id;
        rc = epoll_ctl(vo_port, add ? EPOLL_CTL_ADD : EPOLL_CTL_DEL, slot->socket, &event);
#else
        struct kevent event;
        EV_SET(&event, slot->socket, slot->writing ? EVFILT_WRITE : EVFILT_READ,
               add ? EV_ADD : EV_DELETE, 0, 0, (void *)(uintptr_t)slot->id);
        rc = kevent(vo_port, &event, 1, NULL, 0, NULL);
#endif
    } while (rc < 0 && errno == EINTR);
    return rc == 0;
}
#endif

/* Called with the pool lock. Release it before publishing into the shared
   operation registry; the slot can be reused only after native access ends. */
static void vo_socket_complete(VoSocketSlot *slot, int failed) {
#ifndef _WIN32
    if (!vo_socket_watch(slot, 0)) abort();
#endif
    uint64_t id = slot->id;
    size_t received = slot->writing ? 0 : slot->used;
    slot->id = 0;
    slot->data = NULL;
    vo_signal();
    vo_unlock();
    vo_io_finish(id, received, failed);
}

#ifdef _WIN32
static DWORD WINAPI vo_socket_run(void *unused) {
#else
static void *vo_socket_run(void *unused) {
#endif
    (void)unused;
    for (;;) {
#ifdef _WIN32
        DWORD count = 0;
        ULONG_PTR key;
        OVERLAPPED *packet = NULL;
        BOOL ok = GetQueuedCompletionStatus(vo_port, &count, &key, &packet, INFINITE);
        if (!packet) {
            if (!ok) abort();
            break;
        }
        vo_lock();
        VoSocketSlot *slot = (VoSocketSlot *)key;
        if (!slot->id || packet != &slot->overlapped) abort();
        if (!ok || slot->cancelled) { vo_socket_complete(slot, 1); continue; }
#else
#ifdef __linux__
        struct epoll_event event;
        int rc = epoll_wait(vo_port, &event, 1, -1);
#else
        struct kevent event;
        int rc = kevent(vo_port, NULL, 0, &event, 1, NULL);
#endif
        if (rc < 0 && errno == EINTR) continue;
        if (rc != 1) abort();
#ifdef __linux__
        uint64_t id = event.data.u64;
#else
        uint64_t id = (uintptr_t)event.udata;
#endif
        if (!id) break;
        vo_lock();
        VoSocketSlot *slot = &vo_socket_slots[0];
        if (slot->id != id) slot = &vo_socket_slots[1];
        if (slot->id != id) { vo_unlock(); continue; }
        unsigned char *data = slot->data + slot->used;
        size_t request = vo_socket_request(slot);
        ssize_t count = slot->writing ? send(slot->socket, data, request, MSG_NOSIGNAL) :
                                        recv(slot->socket, data, request, 0);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                vo_unlock();
                continue;
            }
            vo_socket_complete(slot, 1);
            continue;
        }
#endif
        slot->used += (size_t)count;
        if (!count || slot->used == slot->length) {
            vo_socket_complete(slot, !count && slot->writing);
            continue;
        }
#ifdef _WIN32
        if (!vo_socket_issue(slot)) { vo_socket_complete(slot, 1); continue; }
#endif
        vo_unlock();
    }
    return 0;
}

static void vo_socket_port_close(void) {
#ifdef _WIN32
    if (vo_port && !CloseHandle(vo_port)) abort();
    vo_port = NULL;
#else
#ifdef __linux__
    if (vo_stop_fd >= 0 && close(vo_stop_fd)) abort();
    vo_stop_fd = -1;
#endif
    if (vo_port >= 0 && close(vo_port)) abort();
    vo_port = -1;
#endif
}

static int vo_socket_start(VoSocket reader, VoSocket writer) {
    vo_socket_slots[0].socket = reader;
    vo_socket_slots[1].socket = writer;
    vo_socket_slots[1].writing = 1;
#ifdef _WIN32
    vo_port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    if (!vo_port) return 0;
    for (int i = 0; i < 2; ++i) {
        VoSocketSlot *slot = &vo_socket_slots[i];
        if (!CreateIoCompletionPort((HANDLE)slot->socket, vo_port, (ULONG_PTR)slot, 0)) goto failed;
    }
    vo_socket_thread = CreateThread(NULL, 0, vo_socket_run, NULL, 0, NULL);
    if (!vo_socket_thread) goto failed;
#else
    for (int i = 0; i < 2; ++i) {
        int fd = vo_socket_slots[i].socket;
        int flags = fcntl(fd, F_GETFL);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK)) return 0;
    }
#ifdef __linux__
    vo_port = epoll_create1(EPOLL_CLOEXEC);
    vo_stop_fd = eventfd(0, EFD_CLOEXEC);
    struct epoll_event stop = {.events = EPOLLIN};
    if (vo_port < 0 || vo_stop_fd < 0 || epoll_ctl(vo_port, EPOLL_CTL_ADD, vo_stop_fd, &stop)) goto failed;
#else
    vo_port = kqueue();
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
    if (vo_port < 0 || kevent(vo_port, &stop, 1, NULL, 0, NULL)) goto failed;
#endif
    if (pthread_create(&vo_socket_thread, NULL, vo_socket_run, NULL)) goto failed;
#endif
    vo_socket_started = 1;
    return 1;
failed:
    vo_socket_port_close();
    return 0;
}

static void vo_socket_cancel(void *value) {
    uint64_t id = *(uint64_t *)value;
    vo_io_cancel(value);
    vo_lock();
    for (int i = 0; i < 2; ++i) {
        VoSocketSlot *slot = &vo_socket_slots[i];
        if (slot->id != id) continue;
#ifdef _WIN32
        slot->cancelled = 1;
        if (!CancelIoEx((HANDLE)slot->socket, &slot->overlapped) && GetLastError() != ERROR_NOT_FOUND)
            abort();
#else
        vo_socket_complete(slot, 1);
        return;
#endif
    }
    vo_unlock();
}

typedef enum { VO_SOCKET_SUBMITTED, VO_SOCKET_BUSY, VO_SOCKET_ERROR } VoSocketStatus;

static VoSocketStatus vo_socket_submit(const void *source, size_t length, size_t slice,
                                       uint64_t *id, VoOwner *guard) {
    if (!length || !slice || length > VO_SOCKET_CAPACITY) return VO_SOCKET_ERROR;
    VoSocketSlot *slot = &vo_socket_slots[source != NULL];
    unsigned char *data;
    *id = vo_io_begin(length, &data);
    if (!*id) {
        vo_co_checkpoint();
        fputs("VO4 operation allocation failed\n", stderr);
        vo_cleanup_and_exit();
    }
    vo_track_value(guard, id, vo_socket_cancel, NULL);
    if (source) memcpy(data, source, length);
    vo_lock();
    int busy = slot->id != 0;
    if (!busy) {
        slot->id = *id;
        slot->data = data;
        slot->length = length;
        slot->slice = slice;
        slot->used = slot->cancelled = 0;
#ifdef _WIN32
        int issued = vo_socket_issue(slot);
#else
        int issued = vo_socket_watch(slot, 1);
#endif
        if (issued) { vo_unlock(); return VO_SOCKET_SUBMITTED; }
        slot->id = 0;
        slot->data = NULL;
    }
    vo_unlock();
    vo_io_finish(*id, 0, 1);
    vo_release_owner();
    return busy ? VO_SOCKET_BUSY : VO_SOCKET_ERROR;
}

static VoIoResult vo_socket_receive(uint64_t id, VoWeakControl *target, uint64_t epoch,
                                    size_t offset, size_t length, size_t *written) {
    vo_io_wait_ready(id, UINT64_MAX);
    VoNativeBuffer *buffer = (VoNativeBuffer *)vo_weak_target(target);
    if (!buffer || buffer->view_epoch != epoch || epoch == UINT64_MAX ||
        offset > buffer->length || length > buffer->length - offset)
        return VO_IO_GONE;
    return vo_io_receive(id, buffer->bytes + offset, length, written);
}

static void vo_socket_join(void) {
    if (!vo_socket_started) return;
    vo_lock();
    while (vo_socket_slots[0].id || vo_socket_slots[1].id) vo_wait();
    vo_unlock();
#ifdef _WIN32
    if (!PostQueuedCompletionStatus(vo_port, 0, 0, NULL) ||
        WaitForSingleObject(vo_socket_thread, INFINITE) != WAIT_OBJECT_0 ||
        !CloseHandle(vo_socket_thread)) abort();
#else
#ifdef __linux__
    if (eventfd_write(vo_stop_fd, 1)) abort();
#else
    struct kevent stop;
    EV_SET(&stop, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
    if (kevent(vo_port, &stop, 1, NULL, 0, NULL)) abort();
#endif
    if (pthread_join(vo_socket_thread, NULL)) abort();
#endif
    vo_socket_port_close();
    vo_socket_started = 0;
}

#endif
