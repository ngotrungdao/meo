#define _DARWIN_C_SOURCE 1
#include "native_macos_stream.h"
#include "native_macos_signals.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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

static const int interrupt_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
static volatile sig_atomic_t stream_interrupted;

typedef struct {
    const unsigned char *data;
    size_t size;
} MacMapLine;

static int map_next_line(const unsigned char *data, size_t size, size_t *position, MacMapLine *line) {
    if (*position >= size)
        return 0;
    const unsigned char *end = memchr(data + *position, '\n', size - *position);
    if (!end)
        return 0;
    line->data = data + *position;
    line->size = (size_t)(end - line->data);
    *position += line->size + 1;
    return 1;
}

static int map_line_equals(MacMapLine line, const char *text) {
    size_t length = strlen(text);
    return line.size == length && !memcmp(line.data, text, length);
}

static int map_safe_path(const char *path) {
    if (!path || *path != '/' || !strncmp(path, "/dev/fd/", 8))
        return 0;
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        if (*p < 32 || *p == 127)
            return 0;
    return 1;
}

static int map_line_path(MacMapLine line, const char *prefix, const char *path) {
    size_t a = strlen(prefix), b = strlen(path);
    return a <= line.size && b == line.size - a &&
           !memcmp(line.data, prefix, a) && !memcmp(line.data + a, path, b);
}

static int map_object_record(MacMapLine line, size_t expected, MacMapLine *path) {
    size_t p = 0, number = 0, digits = 0;
    if (line.size < 5 || line.data[p++] != '[')
        return 0;
    while (p < line.size && line.data[p] == ' ')
        ++p;
    while (p < line.size && line.data[p] >= '0' && line.data[p] <= '9') {
        unsigned value = line.data[p++] - '0';
        if (number > (SIZE_MAX - value) / 10)
            return 0;
        number = number * 10 + value;
        ++digits;
    }
    if (!digits || number != expected || p > line.size - 2 ||
        line.data[p++] != ']' || line.data[p++] != ' ' || p == line.size)
        return 0;
    path->data = line.data + p;
    path->size = line.size - p;
    return 1;
}

int meo_macos_parse_link_map(const unsigned char *data, size_t size,
                             const MacNativeMapInputs *inputs,
                             unsigned char *selected, size_t selected_size) {
    unsigned char *seen = NULL;
    size_t total = 0, position = 0, record = 0;
    MacMapLine line, path;
    int ok = 0, symbols = 0, symbol_header = 0;
    if (!data || !inputs || !map_safe_path(inputs->output_path) ||
        (inputs->cpu != 0x0100000cu && inputs->cpu != 0x01000007u) ||
        (inputs->object_count && !inputs->object_fds) ||
        (inputs->archive_count && !inputs->archives) ||
        (inputs->other_count && !inputs->other_paths) ||
        (inputs->dynamic_count && !inputs->dynamic_fds))
        goto cleanup;
    for (size_t i = 0; i < inputs->archive_count; ++i) {
        if (inputs->archives[i].fd < 0 || inputs->archives[i].member_count > UINT32_MAX ||
            inputs->archives[i].member_count > SIZE_MAX - total)
            goto cleanup;
        total += inputs->archives[i].member_count;
        for (size_t j = 0; j < i; ++j)
            if (inputs->archives[i].fd == inputs->archives[j].fd)
                goto cleanup;
    }
    if (total != selected_size || (total && !selected) ||
        inputs->object_count > SIZE_MAX - total ||
        inputs->other_count > SIZE_MAX - total - inputs->object_count ||
        inputs->dynamic_count > SIZE_MAX - total - inputs->object_count - inputs->other_count)
        goto cleanup;
    for (size_t i = 0; i < inputs->object_count; ++i) {
        if (inputs->object_fds[i] < 0)
            goto cleanup;
        for (size_t j = 0; j < i; ++j)
            if (inputs->object_fds[i] == inputs->object_fds[j])
                goto cleanup;
        for (size_t j = 0; j < inputs->archive_count; ++j)
            if (inputs->object_fds[i] == inputs->archives[j].fd)
                goto cleanup;
    }
    for (size_t i = 0; i < inputs->other_count; ++i) {
        if (!map_safe_path(inputs->other_paths[i]) ||
            !strcmp(inputs->other_paths[i], inputs->output_path))
            goto cleanup;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(inputs->other_paths[i], inputs->other_paths[j]))
                goto cleanup;
    }
    for (size_t i = 0; i < inputs->dynamic_count; ++i) {
        if (inputs->dynamic_fds[i] < 0)
            goto cleanup;
        for (size_t j = 0; j < i; ++j)
            if (inputs->dynamic_fds[i] == inputs->dynamic_fds[j])
                goto cleanup;
        for (size_t j = 0; j < inputs->object_count; ++j)
            if (inputs->dynamic_fds[i] == inputs->object_fds[j])
                goto cleanup;
        for (size_t j = 0; j < inputs->archive_count; ++j)
            if (inputs->dynamic_fds[i] == inputs->archives[j].fd)
                goto cleanup;
    }
    for (size_t i = 0; i < size; ++i)
        if ((data[i] < 32 && data[i] != '\n' && data[i] != '\t') || data[i] == 127)
            goto cleanup;
    size_t seen_size = total + inputs->object_count + inputs->other_count + inputs->dynamic_count;
    if (!(seen = calloc(seen_size ? seen_size : 1, 1)))
        goto cleanup;
    if (!map_next_line(data, size, &position, &line) ||
        !map_line_path(line, "# Path: ", inputs->output_path) ||
        !map_next_line(data, size, &position, &line) ||
        !map_line_equals(line, inputs->cpu == 0x0100000cu ? "# Arch: arm64" : "# Arch: x86_64") ||
        !map_next_line(data, size, &position, &line) || !map_line_equals(line, "# Object files:"))
        goto cleanup;
    for (;;) {
        if (!map_next_line(data, size, &position, &line))
            goto cleanup;
        if (map_line_equals(line, "# Sections:"))
            break;
        if (!map_object_record(line, record, &path))
            goto cleanup;
        if (!record) {
            if (!map_line_equals(path, "linker synthesized"))
                goto cleanup;
        } else if (path.size >= 8 && !memcmp(path.data, "/dev/fd/", 8)) {
            size_t p = 8, fd = 0, digits = 0;
            while (p < path.size && path.data[p] >= '0' && path.data[p] <= '9') {
                unsigned value = path.data[p++] - '0';
                if (fd > ((size_t)INT_MAX - value) / 10)
                    goto cleanup;
                fd = fd * 10 + value;
                ++digits;
            }
            if (!digits || (digits > 1 && path.data[8] == '0'))
                goto cleanup;
            if (p == path.size) {
                size_t i = 0;
                while (i < inputs->object_count && inputs->object_fds[i] != (int)fd)
                    ++i;
                if (i < inputs->object_count) {
                    if (seen[total + i]++)
                        goto cleanup;
                } else {
                    size_t j = 0;
                    while (j < inputs->dynamic_count && inputs->dynamic_fds[j] != (int)fd)
                        ++j;
                    if (j == inputs->dynamic_count ||
                        seen[total + inputs->object_count + inputs->other_count + j]++)
                        goto cleanup;
                }
            } else {
                size_t i = 0, offset = 0, member = 0;
                while (i < inputs->archive_count && inputs->archives[i].fd != (int)fd) {
                    offset += inputs->archives[i].member_count;
                    ++i;
                }
                if (i == inputs->archive_count || path.size - p != sizeof("(meo_m_00000000.o)") - 1 ||
                    memcmp(path.data + p, "(meo_m_", 7) ||
                    memcmp(path.data + p + 15, ".o)", 3))
                    goto cleanup;
                for (size_t j = 0; j < 8; ++j) {
                    unsigned char c = path.data[p + 7 + j];
                    if (c >= '0' && c <= '9')
                        member = member * 16 + (c - '0');
                    else if (c >= 'a' && c <= 'f')
                        member = member * 16 + (c - 'a' + 10);
                    else
                        goto cleanup;
                }
                if (member >= inputs->archives[i].member_count || seen[offset + member]++)
                    goto cleanup;
            }
        } else {
            size_t i = 0;
            while (i < inputs->other_count && !map_line_equals(path, inputs->other_paths[i]))
                ++i;
            if (i == inputs->other_count || seen[total + inputs->object_count + i]++)
                goto cleanup;
        }
        if (record == SIZE_MAX)
            goto cleanup;
        ++record;
    }
    if (!record)
        goto cleanup;
    /* A listed ordinary object is an unconditional linker input, unlike an
       archive member.  Omitting it would make later reference and witness
       checks incomplete even if every reported path were allowed. */
    for (size_t i = 0; i < inputs->object_count; ++i)
        if (!seen[total + i])
            goto cleanup;
    for (size_t i = 0; i < inputs->dynamic_count; ++i)
        if (!seen[total + inputs->object_count + inputs->other_count + i])
            goto cleanup;
    if (!map_next_line(data, size, &position, &line) || line.size < 10 ||
        memcmp(line.data, "# Address\t", 10))
        goto cleanup;
    while (map_next_line(data, size, &position, &line)) {
        if (symbols && !symbol_header) {
            if (line.size < 10 || memcmp(line.data, "# Address\t", 10))
                goto cleanup;
            symbol_header = 1;
        } else if (map_line_equals(line, "# Symbols:")) {
            if (symbols)
                goto cleanup;
            symbols = 1;
        } else if (map_line_equals(line, "# Object files:") || map_line_equals(line, "# Sections:")) {
            goto cleanup;
        }
    }
    if (!symbol_header || position != size)
        goto cleanup;
    if (total)
        memcpy(selected, seen, total);
    ok = 1;
cleanup:
    free(seen);
    if (!ok)
        fputs("could not validate macOS linker map\n", stderr);
    return ok;
}

static void stream_signal_handler(int signal_number) {
    stream_interrupted = signal_number;
}

static int mask_stream_signals(MacStreamSignals *guard) {
    if (sigemptyset(&guard->signals))
        return 0;
    for (size_t i = 0; i < sizeof(interrupt_signals) / sizeof(interrupt_signals[0]); ++i)
        if (sigaddset(&guard->signals, interrupt_signals[i]))
            return 0;
    if (sigprocmask(SIG_BLOCK, &guard->signals, &guard->previous_mask))
        return 0;
    guard->masked = 1;
    return 1;
}

static int prepare_stream_signals(MacStreamSignals *guard) {
    struct sigaction action = {0};
    if (!mask_stream_signals(guard)) return 0;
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

int meo_macos_archive_begin(MacStreamSignals *guard) {
    if (!prepare_stream_signals(guard) ||
        sigprocmask(SIG_SETMASK, &guard->previous_mask, NULL)) {
        fputs("could not prepare macOS archive signals\n", stderr);
        if (!restore_stream_signals(guard))
            fputs("could not restore macOS archive signals\n", stderr);
        return 0;
    }
    guard->masked = 0;
    return 1;
}

int meo_macos_archive_interrupted(void) {
    return stream_interrupted != 0;
}

int meo_macos_archive_end(MacStreamSignals *guard) {
    int ok = block_stream_signals(guard);
    if (stream_interrupted) {
        fputs("macOS archive build interrupted\n", stderr);
        ok = 0;
    }
    if (!restore_stream_signals(guard)) {
        fputs("could not restore macOS archive signals\n", stderr);
        ok = 0;
    }
    return ok;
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

int meo_macos_stream_link(const char *backend, char **arguments,
                          const MacNativeStream *streams, size_t count) {
    return stream_link(backend, arguments, streams, count, 0, 0, NULL, NULL, NULL);
}

int meo_macos_stream_link_map(const char *backend, char **arguments,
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

static int mac_run_tool(const char *backend, char **arguments, const int *inputs, size_t count,
                        unsigned char **result, size_t *result_size, int propagate) {
    MacStreamSignals guard = {0};
    unsigned char *output = NULL;
    size_t length = 0;
    int read_fd = -1, write_fd = -1, ok = 0, status, grouped = 0;
    pid_t child = -1;
    if (!!result != !!result_size || (count && !inputs) || (propagate && !result)) {
        fputs("invalid macOS object snapshot output\n", stderr);
        return 0;
    }
    if (result) {
        *result = NULL;
        *result_size = 0;
    }
    if (!backend || !*backend || !arguments || !arguments[0]) {
        fputs("invalid macOS object snapshot arguments\n", stderr);
        return 0;
    }
    if (result) {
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
    }
    /* Archive children borrow the outer handlers. Block across fork
       without clearing cancellation raised during capture or staging. */
    if (!(propagate ? prepare_stream_signals(&guard) : mask_stream_signals(&guard))) {
        fputs("could not prepare macOS object snapshot signals\n", stderr);
        goto cleanup;
    }
    if (stream_interrupted) goto cleanup;
    child = fork();
    if (child < 0) {
        fputs("could not start macOS object compilation\n", stderr);
        goto cleanup;
    }
    if (!child) {
        if (setpgid(0, 0) || sigprocmask(SIG_SETMASK, &guard.previous_mask, NULL) ||
            !reset_child_signals())
            _exit(125);
        for (size_t i = 0; i < count; ++i)
            if (fcntl(inputs[i], F_SETFD, 0)) _exit(125);
        if (result && (close(read_fd) ||
            (write_fd != STDOUT_FILENO && dup2(write_fd, STDOUT_FILENO) < 0) ||
            fcntl(STDOUT_FILENO, F_SETFD, 0) ||
            (write_fd != STDOUT_FILENO && close(write_fd))))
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
    if (result) {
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
    if (!WIFEXITED(status) || WEXITSTATUS(status) || (result && !length)) {
        fputs(result ? "macOS object compiler did not produce an object snapshot\n" :
                       "macOS archive tool failed\n", stderr);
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
    if (propagate) {
        if (!finish_stream_signals(&guard)) ok = 0;
    } else {
        if (!restore_stream_signals(&guard) || stream_interrupted) ok = 0;
    }
    if (ok && result) {
        *result = output;
        *result_size = length;
    } else {
        free(output);
    }
    return ok;
}

int meo_macos_compile_memory(const char *backend, char **arguments,
                             unsigned char **result, size_t *result_size) {
    return mac_run_tool(backend, arguments, NULL, 0, result, result_size, 1);
}

int meo_macos_archive_tool(char **arguments, const int *inputs, size_t count,
                           unsigned char **result, size_t *result_size) {
    return mac_run_tool(arguments ? arguments[0] : NULL, arguments, inputs, count, result, result_size, 0);
}
