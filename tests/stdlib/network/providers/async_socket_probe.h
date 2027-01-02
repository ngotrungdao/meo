#include "../../../../runtime/concurrency/socket_pilot.h"

#ifdef _WIN32
#define MEO_BAD_SOCKET INVALID_SOCKET
static int winsock_ready;
#else
#include <poll.h>
#define MEO_BAD_SOCKET (-1)
#endif
static MeoSocket listener = MEO_BAD_SOCKET, reader = MEO_BAD_SOCKET, writer = MEO_BAD_SOCKET;

static void probe_close_socket(MeoSocket *socket) {
    if (*socket == MEO_BAD_SOCKET) return;
#ifdef _WIN32
    if (closesocket(*socket)) abort();
#else
    if (close(*socket)) abort();
#endif
    *socket = MEO_BAD_SOCKET;
}

static void probe_close_pair(void) {
    meo_socket_join();
    probe_close_socket(&reader);
    probe_close_socket(&writer);
    probe_close_socket(&listener);
}

static void meo_probe_socket_shutdown(void) {
    probe_close_pair();
#ifdef _WIN32
    if (winsock_ready && WSACleanup()) abort();
#endif
}

static const unsigned char payload[MEO_SOCKET_CAPACITY];

static int probe_fill_writer(void) {
#ifdef _WIN32
    u_long enabled = 1;
    if (ioctlsocket(writer, FIONBIO, &enabled)) return 0;
#else
    if (fcntl(writer, F_SETFL, O_NONBLOCK)) return 0;
#endif
    for (;;) {
        int sent = send(writer, (const char *)payload, sizeof(payload), 0);
        if (sent > 0) continue;
#ifdef _WIN32
        return sent < 0 && WSAGetLastError() == WSAEWOULDBLOCK;
#else
        if (sent < 0 && errno == EINTR) continue;
        if (!sent || (errno != EAGAIN && errno != EWOULDBLOCK)) return 0;
        /* Initial ACKs can free space even though the peer never reads. */
        struct pollfd fd = {.fd = writer, .events = POLLOUT};
        int ready = poll(&fd, 1, 30);
        if (!ready) return 1;
        if (ready < 0 && errno != EINTR) return 0;
#endif
    }
}

static void probe_open_pair(int pressure) {
#ifdef _WIN32
    int size = sizeof(struct sockaddr_in);
#else
    socklen_t size = sizeof(struct sockaddr_in);
#endif
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_addr.owned_addr = htonl(INADDR_LOOPBACK);
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    writer = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == MEO_BAD_SOCKET || writer == MEO_BAD_SOCKET) goto failed;
    int small = 4096;
    if (pressure &&
        (setsockopt(listener, SOL_SOCKET, SO_RCVBUF, (const char *)&small, sizeof(small)) ||
         setsockopt(writer, SOL_SOCKET, SO_SNDBUF, (const char *)&small, sizeof(small))))
        goto failed;
    if (bind(listener, (struct sockaddr *)&local, size) || listen(listener, 1) ||
        getsockname(listener, (struct sockaddr *)&local, &size) ||
        connect(writer, (struct sockaddr *)&local, size))
        goto failed;
    reader = accept(listener, NULL, NULL);
    probe_close_socket(&listener);
    if (reader != MEO_BAD_SOCKET && (!pressure || probe_fill_writer()) && meo_socket_start(reader, writer)) return;
failed:
    fputs("MEO loopback setup failed\n", stderr);
    meo_cleanup_and_exit();
}

void meo_probe_socket_open(void) {
#ifdef _WIN32
    WSADATA info;
    if (WSAStartup(MAKEWORD(2, 2), &info)) {
        fputs("MEO Winsock setup failed\n", stderr);
        meo_cleanup_and_exit();
    }
    winsock_ready = 1;
#endif
    probe_open_pair(0);
}

void meo_probe_socket_pending(void) {
    uint64_t id;
    MeoOwner guard;
    if (meo_socket_submit(NULL, 8, 2, &id, &guard) != MEO_SOCKET_SUBMITTED) abort();
    meo_io_wait_ready(id, UINT64_MAX);
    abort();
}

void meo_probe_socket_busy(void) {
    uint64_t id;
    MeoOwner guard;
    if (meo_socket_submit(NULL, MEO_SOCKET_CAPACITY + 1, 1, &id, &guard) != MEO_SOCKET_ERROR ||
        meo_socket_submit(NULL, 1, 1, &id, &guard) != MEO_SOCKET_BUSY)
        abort();
}

static void probe_write(void) {
    unsigned char source[] = "snapshot";
    uint64_t id;
    MeoOwner guard;
    size_t written = 0;
    if (meo_socket_submit(source, 8, 3, &id, &guard) != MEO_SOCKET_SUBMITTED) abort();
    memset(source, 0, sizeof(source));
    if (meo_io_await(id, UINT64_MAX, NULL, 0, &written) != MEO_IO_COMMITTED) abort();
    meo_release_owner();
}

void meo_probe_socket_exchange(int64_t mode) {
    /* A cancelled IOCP read still owns its slot until the kernel replies. */
    for (;;) {
        meo_lock();
        int pending = meo_socket_slots[0].id != 0;
        meo_unlock();
        if (!pending) break;
        meo_io_wait_ready(0, meo_millis() + 1);
    }
    uint64_t id;
    MeoOwner guard, weak, owner;
    if (meo_socket_submit(NULL, 8, 2, &id, &guard) != MEO_SOCKET_SUBMITTED) abort();
    MeoNativeBuffer *buffer = meo_native_buffer_new(&owner, 10);
    MeoIoDestination dst;
    if (meo_io_capture(&dst, &weak, buffer, SIZE_MAX, 1) ||
        meo_io_capture(&dst, &weak, buffer, 1, SIZE_MAX) ||
        !meo_io_capture(&dst, &weak, buffer, 1, 8)) abort();
    if (mode == 1) {
        meo_native_buffer_resize(buffer, 4);
        meo_native_buffer_resize(buffer, 10);
    }
    if (mode == 2 || mode == 4) {
        meo_disarm_owner_any(&owner);
        meo_destroy_subtree(&buffer->header);
        buffer = mode == 4 ? meo_native_buffer_new(&owner, 10) : NULL;
    }
    probe_write();
    if (mode == 3) {
        meo_io_wait_ready(id, UINT64_MAX);
        meo_io_cancel(&id);
    }
    size_t written = 99;
    MeoIoResult result = meo_io_await_buffer(id, UINT64_MAX, &dst, &written);
    if (!mode) {
        if (result != MEO_IO_COMMITTED || written != 8 || buffer->bytes[0] || buffer->bytes[9] ||
            memcmp(buffer->bytes + 1, "snapshot", 8)) abort();
        meo_io_cancel(&id);
        if (memcmp(buffer->bytes + 1, "snapshot", 8)) abort();
    } else if (result != MEO_IO_GONE || written != 99 || (mode != 2 && buffer->bytes[1])) {
        abort();
    }
    if (mode != 2) meo_release_owner();
    meo_release_owner();
    meo_release_owner();
}

void meo_probe_socket_eof(void) {
    uint64_t id;
    MeoOwner guard;
    size_t written = 99;
    unsigned char out[10] = {0};
    if (meo_socket_submit(NULL, sizeof(out), 3, &id, &guard) != MEO_SOCKET_SUBMITTED) abort();
    probe_write();
#ifdef _WIN32
    if (shutdown(writer, SD_SEND)) abort();
#else
    if (shutdown(writer, SHUT_WR)) abort();
#endif
    if (meo_io_await(id, UINT64_MAX, out, sizeof(out), &written) != MEO_IO_COMMITTED ||
        written != 8 || memcmp(out, "snapshot", 8) || out[8]) abort();
    meo_release_owner();
    probe_close_pair();

    /* No peer drain: the native send must stop making progress. */
    probe_open_pair(1);
    if (meo_socket_submit(payload, sizeof(payload), sizeof(payload), &id, &guard) != MEO_SOCKET_SUBMITTED)
        abort();
    if (meo_io_await(id, meo_millis() + 20, NULL, 0, &written) != MEO_IO_TIMEOUT) {
        fputs("expected blocked loopback send\n", stderr);
        abort();
    }
    meo_release_owner();
    probe_close_pair();
    probe_open_pair(0);
}
