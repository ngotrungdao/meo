#define _DARWIN_C_SOURCE 1
#include "native_macos_stream.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int read_fd, write_fd;
    int input_fd;
    pid_t writer;
    char path[64];
    char *original_argument;
} MacStreamPipe;

typedef struct {
    sigset_t signals, previous_mask;
    struct sigaction previous[4];
    unsigned installed;
    int masked;
} MacStreamSignals;

static const int interrupt_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
static volatile sig_atomic_t stream_interrupted;

static void stream_signal_handler(int signal_number) {
    stream_interrupted = signal_number;
}

static int prepare_stream_signals(MacStreamSignals *guard) {
    struct sigaction action = {0};
    if (sigemptyset(&guard->signals))
        return 0;
    for (size_t i = 0; i < sizeof(interrupt_signals) / sizeof(interrupt_signals[0]); ++i)
        if (sigaddset(&guard->signals, interrupt_signals[i]))
            return 0;
    if (sigprocmask(SIG_BLOCK, &guard->signals, &guard->previous_mask))
        return 0;
    guard->masked = 1;
    stream_interrupted = 0;
    action.sa_handler = stream_signal_handler;
    if (sigemptyset(&action.sa_mask))
        return 0;
    for (size_t i = 0; i < sizeof(interrupt_signals) / sizeof(interrupt_signals[0]); ++i) {
        if (sigaction(interrupt_signals[i], NULL, &guard->previous[i]))
            return 0;
        if (guard->previous[i].sa_handler != SIG_IGN &&
            sigaction(interrupt_signals[i], &action, NULL))
            return 0;
        ++guard->installed;
    }
    return 1;
}

static int restore_stream_signals(MacStreamSignals *guard) {
    int ok = 1;
    for (unsigned i = 0; i < guard->installed; ++i)
        if (sigaction(interrupt_signals[i], &guard->previous[i], NULL))
            ok = 0;
    if (guard->masked && sigprocmask(SIG_SETMASK, &guard->previous_mask, NULL))
        ok = 0;
    return ok;
}

static int block_stream_signals(MacStreamSignals *guard) {
    if (!guard->installed || guard->masked)
        return 1;
    if (sigprocmask(SIG_BLOCK, &guard->signals, NULL)) {
        fputs("could not block macOS native build signals\n", stderr);
        return 0;
    }
    guard->masked = 1;
    return 1;
}

static int finish_stream_signals(MacStreamSignals *guard) {
    int interrupted = guard->installed ? stream_interrupted : 0;
    int ok = restore_stream_signals(guard);
    if (!ok)
        fputs("could not restore macOS native build signals\n", stderr);
    if (interrupted) {
        if (raise(interrupted))
            fputs("could not propagate macOS native build signal\n", stderr);
        ok = 0;
    }
    return ok;
}

static int close_stream_fd(int *fd) {
    if (*fd < 0)
        return 1;
    sigset_t all, previous;
    int masked = !sigfillset(&all) && !sigprocmask(SIG_BLOCK, &all, &previous);
    int result = close(*fd);
    *fd = -1;
    int restored = masked && !sigprocmask(SIG_SETMASK, &previous, NULL);
    return result == 0 && restored;
}

static int wait_stream_child(pid_t child, int *status, int interruptible) {
    for (;;) {
        if (interruptible && stream_interrupted) {
            errno = EINTR;
            return 0;
        }
        pid_t waited = waitpid(child, status, interruptible ? WNOHANG : 0);
        if (waited == child)
            return 1;
        if (waited < 0 && errno != EINTR)
            return 0;
        if (!waited) {
            struct timespec delay = {0, 10000000};
            if (nanosleep(&delay, NULL) && errno != EINTR)
                return 0;
        }
    }
}

static int reset_child_signals(void) {
    struct sigaction action = {0};
    sigset_t unblocked;
    action.sa_handler = SIG_DFL;
    if (sigemptyset(&action.sa_mask) || sigaction(SIGPIPE, &action, NULL) ||
        sigaction(SIGTERM, &action, NULL) || sigemptyset(&unblocked) ||
        sigaddset(&unblocked, SIGPIPE) || sigaddset(&unblocked, SIGTERM) ||
        sigprocmask(SIG_UNBLOCK, &unblocked, NULL))
        return 0;
    return 1;
}

static int read_stream_output(int fd, size_t limit, unsigned char **result, size_t *result_size) {
    unsigned char *output = NULL;
    size_t length = 0, capacity = 0;
    int ok = 0;
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK)) {
        fputs("could not prepare macOS build output pipe\n", stderr);
        goto cleanup;
    }
    for (;;) {
        unsigned char buffer[65536];
        if (stream_interrupted)
            goto cleanup;
        ssize_t bytes = read(fd, buffer, sizeof(buffer));
        if (bytes > 0) {
            if ((size_t)bytes > limit - length) {
                fputs("macOS build output exceeds its size limit\n", stderr);
                goto cleanup;
            }
            size_t needed = length + (size_t)bytes;
            if (needed > capacity) {
                size_t next = capacity ? capacity : sizeof(buffer);
                if (next > limit)
                    next = limit;
                while (next < needed) {
                    if (next > limit / 2) {
                        next = limit;
                        break;
                    }
                    next *= 2;
                }
                unsigned char *grown = realloc(output, next);
                if (!grown) {
                    fputs("could not allocate macOS build output\n", stderr);
                    goto cleanup;
                }
                output = grown;
                capacity = next;
            }
            memcpy(output + length, buffer, (size_t)bytes);
            length = needed;
        } else if (!bytes) {
            break;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            struct timespec delay = {0, 10000000};
            if (nanosleep(&delay, NULL) && errno != EINTR) {
                fputs("could not wait for macOS build output\n", stderr);
                goto cleanup;
            }
        } else {
            fputs("could not read macOS build output\n", stderr);
            goto cleanup;
        }
    }
    *result = output;
    *result_size = length;
    output = NULL;
    ok = 1;
cleanup:
    free(output);
    return ok;
}

static void write_stream_child(MacStreamPipe *pipes, size_t count, size_t index,
                               const MacNativeStream *stream, const sigset_t *mask,
                               int map_read_fd, int map_write_fd) {
    if (sigprocmask(SIG_SETMASK, mask, NULL) || !reset_child_signals())
        _exit(125);
    if ((map_read_fd >= 0 && close(map_read_fd)) ||
        (map_write_fd >= 0 && close(map_write_fd)))
        _exit(125);
    for (size_t i = 0; i < count; ++i) {
        if (close(pipes[i].read_fd) || (i != index && close(pipes[i].write_fd)))
            _exit(125);
    }
    size_t offset = 0;
    while (offset < stream->size) {
        size_t chunk = stream->size - offset;
        if (chunk > 1048576)
            chunk = 1048576;
        ssize_t written = write(pipes[index].write_fd, stream->data + offset, chunk);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
            _exit(125);
        offset += (size_t)written;
    }
    if (close(pipes[index].write_fd))
        _exit(125);
    _exit(0);
}

static int stream_link(const char *backend, char **arguments,
                       const MacNativeStream *streams, size_t count, size_t map_argument,
                       size_t max_map_size, unsigned char **map, size_t *map_size, int *stream_fds) {
    MacStreamPipe *pipes = NULL;
    MacStreamSignals guard = {0};
    pid_t linker = -1;
    size_t argument_count = 0, initialized = 0;
    int map_read_fd = -1, map_write_fd = -1;
    unsigned char *map_output = NULL;
    size_t map_length = 0;
    char map_path[64], *original_map_argument = NULL;
    int capture_map = map != NULL;
    int ok = 0, status, failed = 0, linker_group = 0;
    if (!backend || !*backend || !arguments || !arguments[0] || !streams || !count ||
        count > SIZE_MAX / sizeof(*pipes)) {
        fputs("invalid macOS archive streaming arguments\n", stderr);
        return 0;
    }
    while (arguments[argument_count])
        ++argument_count;
    if (capture_map && (!map_size || !stream_fds || !max_map_size ||
                        !map_argument || map_argument >= argument_count)) {
        fputs("invalid macOS linker map arguments\n", stderr);
        return 0;
    }
    if (capture_map) {
        *map = NULL;
        *map_size = 0;
    }
    for (size_t i = 0; i < count; ++i) {
        if ((!streams[i].data && streams[i].size) || !streams[i].argument ||
            streams[i].argument >= argument_count ||
            (capture_map && streams[i].argument == map_argument)) {
            fputs("invalid macOS archive stream\n", stderr);
            return 0;
        }
        for (size_t j = 0; j < i; ++j)
            if (streams[i].argument == streams[j].argument) {
                fputs("duplicate macOS archive stream argument\n", stderr);
                return 0;
            }
    }
    pipes = calloc(count, sizeof(*pipes));
    if (!pipes) {
        fputs("could not allocate macOS archive streams\n", stderr);
        return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        int fds[2];
        pipes[i].read_fd = pipes[i].write_fd = -1;
        pipes[i].writer = -1;
        pipes[i].original_argument = arguments[streams[i].argument];
        ++initialized;
        if (pipe(fds)) {
            fputs("could not create macOS archive pipe\n", stderr);
            goto cleanup;
        }
        pipes[i].read_fd = fds[0];
        pipes[i].write_fd = fds[1];
        pipes[i].input_fd = fds[0];
        int length = snprintf(pipes[i].path, sizeof(pipes[i].path), "/dev/fd/%d", fds[0]);
        if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) || fcntl(fds[1], F_SETFD, FD_CLOEXEC) ||
            length < 0 || (size_t)length >= sizeof(pipes[i].path)) {
            fputs("could not prepare macOS archive pipe\n", stderr);
            goto cleanup;
        }
        arguments[streams[i].argument] = pipes[i].path;
    }
    if (capture_map) {
        int fds[2];
        if (pipe(fds)) {
            fputs("could not create macOS linker map pipe\n", stderr);
            goto cleanup;
        }
        map_read_fd = fds[0];
        map_write_fd = fds[1];
        int length = snprintf(map_path, sizeof(map_path), "/dev/fd/%d", map_write_fd);
        if (fcntl(map_read_fd, F_SETFD, FD_CLOEXEC) ||
            fcntl(map_write_fd, F_SETFD, FD_CLOEXEC) ||
            length < 0 || (size_t)length >= sizeof(map_path)) {
            fputs("could not prepare macOS linker map pipe\n", stderr);
            goto cleanup;
        }
        original_map_argument = arguments[map_argument];
        arguments[map_argument] = map_path;
    }
    if (!prepare_stream_signals(&guard)) {
        fputs("could not prepare macOS archive streaming signals\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < count; ++i) {
        pid_t child = fork();
        if (child < 0) {
            fputs("could not start macOS archive writer\n", stderr);
            goto cleanup;
        }
        if (!child)
            write_stream_child(pipes, count, i, &streams[i], &guard.previous_mask,
                               map_read_fd, map_write_fd);
        pipes[i].writer = child;
    }
    linker = fork();
    if (linker < 0) {
        fputs("could not start macOS linker\n", stderr);
        goto cleanup;
    }
    if (!linker) {
        if (setpgid(0, 0) || sigprocmask(SIG_SETMASK, &guard.previous_mask, NULL) ||
            !reset_child_signals())
            _exit(125);
        for (size_t i = 0; i < count; ++i)
            if (close(pipes[i].write_fd) || fcntl(pipes[i].read_fd, F_SETFD, 0))
                _exit(125);
        if (capture_map && (close(map_read_fd) || fcntl(map_write_fd, F_SETFD, 0)))
            _exit(125);
        execvp(backend, arguments);
        _exit(127);
    }
    if (setpgid(linker, linker) && errno != EACCES && errno != ESRCH) {
        fputs("could not isolate macOS linker process group\n", stderr);
        goto cleanup;
    }
    linker_group = 1;
    if (sigprocmask(SIG_SETMASK, &guard.previous_mask, NULL)) {
        fputs("could not resume macOS archive streaming signals\n", stderr);
        goto cleanup;
    }
    guard.masked = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!close_stream_fd(&pipes[i].write_fd))
            failed = 1;
    }
    if (failed) {
        fputs("could not close macOS archive pipe\n", stderr);
        goto cleanup;
    }
    if (capture_map) {
        if (!close_stream_fd(&map_write_fd) ||
            !read_stream_output(map_read_fd, max_map_size, &map_output, &map_length) ||
            !close_stream_fd(&map_read_fd)) {
            fputs("could not capture macOS linker map\n", stderr);
            goto cleanup;
        }
        if (!map_length) {
            fputs("macOS linker produced an empty map\n", stderr);
            goto cleanup;
        }
    }
    if (stream_interrupted)
        goto cleanup;
    if (!wait_stream_child(linker, &status, 1)) {
        if (errno == ECHILD)
            linker = -1;
        if (!stream_interrupted)
            fputs("could not wait for macOS linker\n", stderr);
        goto cleanup;
    }
    linker = -1;
    if (stream_interrupted)
        goto cleanup;
    if (!WIFEXITED(status) || WEXITSTATUS(status)) {
        fputs("macOS linker failed while reading archive streams\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < count; ++i) {
        int flags = fcntl(pipes[i].read_fd, F_GETFL, 0);
        if (flags < 0 || fcntl(pipes[i].read_fd, F_SETFL, flags | O_NONBLOCK)) {
            fputs("could not check macOS archive stream consumption\n", stderr);
            goto cleanup;
        }
        for (;;) {
            unsigned char remaining;
            if (stream_interrupted)
                goto cleanup;
            ssize_t bytes = read(pipes[i].read_fd, &remaining, 1);
            if (bytes > 0) {
                fputs("macOS linker did not consume an entire archive stream\n", stderr);
                goto cleanup;
            }
            if (!bytes)
                break;
            if (errno == EINTR)
                continue;
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                fputs("could not check macOS archive stream consumption\n", stderr);
                goto cleanup;
            }
            struct timespec delay = {0, 10000000};
            if (nanosleep(&delay, NULL) && errno != EINTR) {
                fputs("could not wait for macOS archive stream\n", stderr);
                goto cleanup;
            }
        }
        if (!close_stream_fd(&pipes[i].read_fd)) {
            fputs("could not close macOS archive pipe\n", stderr);
            goto cleanup;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (!wait_stream_child(pipes[i].writer, &status, 1)) {
            if (errno == ECHILD)
                pipes[i].writer = -1;
            if (!stream_interrupted)
                fputs("could not wait for macOS archive writer\n", stderr);
            goto cleanup;
        }
        pipes[i].writer = -1;
        if (stream_interrupted)
            goto cleanup;
        if (!WIFEXITED(status) || WEXITSTATUS(status))
            failed = 1;
    }
    if (failed) {
        fputs("could not write complete macOS archive streams\n", stderr);
        goto cleanup;
    }
    ok = 1;
cleanup:
    if (!block_stream_signals(&guard))
        ok = 0;
    if (linker > 0 && kill(linker_group ? -linker : linker, SIGKILL) && errno != ESRCH)
        fputs("could not stop macOS linker\n", stderr);
    int map_read_closed = close_stream_fd(&map_read_fd);
    int map_write_closed = close_stream_fd(&map_write_fd);
    if (!map_read_closed || !map_write_closed) {
        fputs("could not close macOS linker map pipe\n", stderr);
        ok = 0;
    }
    if (original_map_argument)
        arguments[map_argument] = original_map_argument;
    for (size_t i = 0; i < initialized; ++i) {
        if (pipes[i].writer > 0 && kill(pipes[i].writer, SIGKILL) && errno != ESRCH)
            fputs("could not stop macOS archive writer\n", stderr);
        int read_closed = close_stream_fd(&pipes[i].read_fd);
        int write_closed = close_stream_fd(&pipes[i].write_fd);
        if (!read_closed || !write_closed) {
            fputs("could not close macOS archive pipe\n", stderr);
            ok = 0;
        }
        arguments[streams[i].argument] = pipes[i].original_argument;
    }
    if (linker > 0 && !wait_stream_child(linker, &status, 0)) {
        fputs("could not reap macOS linker\n", stderr);
        ok = 0;
    }
    for (size_t i = 0; i < initialized; ++i)
        if (pipes[i].writer > 0 && !wait_stream_child(pipes[i].writer, &status, 0)) {
            fputs("could not reap macOS archive writer\n", stderr);
            ok = 0;
        }
    int interrupted = guard.installed ? stream_interrupted : 0;
    if (!restore_stream_signals(&guard)) {
        fputs("could not restore macOS native build signals\n", stderr);
        ok = 0;
    }
    if (interrupted)
        ok = 0;
    if (ok && capture_map) {
        for (size_t i = 0; i < count; ++i)
            stream_fds[i] = pipes[i].input_fd;
        *map = map_output;
        *map_size = map_length;
        map_output = NULL;
    }
    free(map_output);
    free(pipes);
    if (interrupted && raise(interrupted))
        fputs("could not propagate macOS native build signal\n", stderr);
    return ok;
}

int vo4_macos_stream_link(const char *backend, char **arguments,
                          const MacNativeStream *streams, size_t count) {
    return stream_link(backend, arguments, streams, count, 0, 0, NULL, NULL, NULL);
}

int vo4_macos_stream_link_map(const char *backend, char **arguments,
                              const MacNativeStream *streams, size_t count, size_t map_argument,
                              size_t max_map_size, unsigned char **map, size_t *map_size,
                              int *stream_fds) {
    if (!map || !map_size) {
        fputs("invalid macOS linker map output\n", stderr);
        return 0;
    }
    *map = NULL;
    *map_size = 0;
    return stream_link(backend, arguments, streams, count, map_argument, max_map_size,
                       map, map_size, stream_fds);
}

int vo4_macos_compile_memory(const char *backend, char **arguments,
                             unsigned char **result, size_t *result_size) {
    MacStreamSignals guard = {0};
    unsigned char *output = NULL;
    size_t length = 0;
    int read_fd = -1, write_fd = -1, ok = 0, status, grouped = 0;
    pid_t child = -1;
    if (!result || !result_size) {
        fputs("invalid macOS object snapshot output\n", stderr);
        return 0;
    }
    *result = NULL;
    *result_size = 0;
    if (!backend || !*backend || !arguments || !arguments[0]) {
        fputs("invalid macOS object snapshot arguments\n", stderr);
        return 0;
    }
    int fds[2];
    if (pipe(fds)) {
        fputs("could not create macOS object snapshot pipe\n", stderr);
        goto cleanup;
    }
    read_fd = fds[0];
    write_fd = fds[1];
    if (fcntl(read_fd, F_SETFD, FD_CLOEXEC) || fcntl(write_fd, F_SETFD, FD_CLOEXEC)) {
        fputs("could not prepare macOS object snapshot pipe\n", stderr);
        goto cleanup;
    }
    if (!prepare_stream_signals(&guard)) {
        fputs("could not prepare macOS object snapshot signals\n", stderr);
        goto cleanup;
    }
    child = fork();
    if (child < 0) {
        fputs("could not start macOS object compilation\n", stderr);
        goto cleanup;
    }
    if (!child) {
        if (setpgid(0, 0) || sigprocmask(SIG_SETMASK, &guard.previous_mask, NULL) ||
            !reset_child_signals() || close(read_fd) ||
            (write_fd != STDOUT_FILENO && dup2(write_fd, STDOUT_FILENO) < 0) ||
            fcntl(STDOUT_FILENO, F_SETFD, 0) ||
            (write_fd != STDOUT_FILENO && close(write_fd)))
            _exit(125);
        execvp(backend, arguments);
        _exit(127);
    }
    if (setpgid(child, child) && errno != EACCES && errno != ESRCH) {
        fputs("could not isolate macOS object compiler\n", stderr);
        goto cleanup;
    }
    grouped = 1;
    if (sigprocmask(SIG_SETMASK, &guard.previous_mask, NULL)) {
        fputs("could not resume macOS object snapshot signals\n", stderr);
        goto cleanup;
    }
    guard.masked = 0;
    if (!close_stream_fd(&write_fd)) {
        fputs("could not close macOS object snapshot pipe\n", stderr);
        goto cleanup;
    }
    if (!read_stream_output(read_fd, SIZE_MAX, &output, &length))
        goto cleanup;
    if (!close_stream_fd(&read_fd)) {
        fputs("could not close macOS object snapshot pipe\n", stderr);
        goto cleanup;
    }
    if (!wait_stream_child(child, &status, 1)) {
        if (errno == ECHILD)
            child = -1;
        if (!stream_interrupted)
            fputs("could not wait for macOS object compiler\n", stderr);
        goto cleanup;
    }
    child = -1;
    if (stream_interrupted)
        goto cleanup;
    if (!WIFEXITED(status) || WEXITSTATUS(status) || !length) {
        fputs("macOS object compiler did not produce an object snapshot\n", stderr);
        goto cleanup;
    }
    ok = 1;
cleanup:
    if (!block_stream_signals(&guard))
        ok = 0;
    if (child > 0 && kill(grouped ? -child : child, SIGKILL) && errno != ESRCH)
        fputs("could not stop macOS object compiler\n", stderr);
    int read_closed = close_stream_fd(&read_fd);
    int write_closed = close_stream_fd(&write_fd);
    if (!read_closed || !write_closed) {
        fputs("could not close macOS object snapshot pipe\n", stderr);
        ok = 0;
    }
    if (child > 0 && !wait_stream_child(child, &status, 0)) {
        fputs("could not reap macOS object compiler\n", stderr);
        ok = 0;
    }
    if (!finish_stream_signals(&guard))
        ok = 0;
    if (ok) {
        *result = output;
        *result_size = length;
    } else {
        free(output);
    }
    return ok;
}
