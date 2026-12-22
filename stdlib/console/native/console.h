/* Host streams are borrowed. Async tasks own their native wait and output copy. */
#ifndef VO4_STD_CONSOLE_H
#define VO4_STD_CONSOLE_H
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

typedef struct VoConsoleJob VoConsoleJob;
#ifdef VO4_READINESS
#ifndef _WIN32
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#endif
struct VoConsoleJob {
    uint64_t id;
    uint8_t *output;
    int64_t length, error;
    int stream, reader, running, stop, oom, busy;
    uint8_t state[3];
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
    int wake[2];
#endif
};
static int vo_console_stopped(VoConsoleJob *job) {
    return job && __atomic_load_n(&job->stop, __ATOMIC_ACQUIRE);
}
#ifndef _WIN32
static int vo_console_wait(VoConsoleJob *job, int fd, short events) {
    struct pollfd fds[] = {{job->wake[0], POLLIN, 0}, {fd, events, 0}};
    int n;
    do { n = poll(fds, 2, -1); } while (n < 0 && errno == EINTR);
    if (n < 0) return errno;
    return fds[0].revents || vo_console_stopped(job) ? ECANCELED : 0;
}
#endif
/* A single reader owns this prefix until delivery. A cancelled job
   leaves even a fully collected line available to the next reader. */
static struct {
    uint8_t *bytes;
    int64_t count, capacity;
    int complete, status;
#ifdef _WIN32
    int high;
#endif
} vo_line;
static void vo_console_clear(void) {
    free(vo_line.bytes);
    memset(&vo_line, 0, sizeof vo_line);
}
#else
#define vo_console_stopped(job) 0
#endif

/* The caller validates UTF-8 and lends the span until this call returns. */
static int64_t vo_console_write(const void *data, int64_t count, int64_t to_error, VoConsoleJob *job) {
    if (count < 0 || (uint64_t)count > SIZE_MAX || (!data && count)) return EINVAL;
    const char *bytes = data;
    size_t length = (size_t)count;
    FILE *stream = to_error ? stderr : stdout;
    errno = 0;
    if (fflush(stream) != 0) {
        return errno ? errno : EIO;
    }
#ifdef _WIN32
    HANDLE console = GetStdHandle(to_error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (console != INVALID_HANDLE_VALUE && GetConsoleMode(console, &mode)) {
        size_t offset = 0;
        while (offset < length) {
            size_t end = offset;
            while (end < length) {
                unsigned char byte = (unsigned char)bytes[end];
                size_t width = byte < 0x80 ? 1 : byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
                if (width > length - end) return EILSEQ;
                if (end - offset + width > 512) break;
                end += width;
            }
            wchar_t wide[512];
            int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes + offset,
                                            (int)(end - offset), wide, 512);
            if (!count) {
                DWORD code = GetLastError();
                return code ? code : ERROR_WRITE_FAULT;
            }
            for (DWORD written, at = 0; at < (DWORD)count; at += written) {
                if (vo_console_stopped(job)) return ERROR_OPERATION_ABORTED;
                BOOL ok = WriteConsoleW(console, wide + at, (DWORD)count - at, &written, NULL);
                if (!ok || !written || written > (DWORD)count - at) {
                    DWORD code = ok ? ERROR_WRITE_FAULT : GetLastError();
                    return code ? code : ERROR_WRITE_FAULT;
                }
            }
            offset = end;
        }
        return 0;
    }
#endif
#if defined(VO4_READINESS) && defined(_WIN32)
    /* CRT text conversion, without a buffered retry at process exit. */
    if (job) {
        while (length) {
            if (vo_console_stopped(job)) return ERROR_OPERATION_ABORTED;
            unsigned part = length > 4096 ? 4096 : (unsigned)length;
            if (_write(_fileno(stream), bytes, part) != (int)part) return errno ? errno : EIO;
            bytes += part; length -= part;
        }
        return 0;
    }
#endif
    /* A short stdio write is an error. Even a full count may have
       set the error indicator. Neither case establishes delivery. */
    if (length) {
        clearerr(stream);
        errno = 0;
        if (fwrite(bytes, 1, length, stream) != length || ferror(stream))
            return errno ? errno : EIO;
    }
    errno = 0;
    return fflush(stream) == 0 ? 0 : (errno ? errno : EIO);
}

static int64_t vo4ConsoleWrite(const void *data, int64_t count, int64_t to_error) {
    return vo_console_write(data, count, to_error, NULL);
}

enum { VO4_LINE_COMPLETE, VO4_LINE_END, VO4_LINE_INVALID, VO4_LINE_MORE };

/* Stdin and the pending Windows LF belong to the process. Keep one
   reader through all chunks, including after task cancellation. */
static unsigned char vo_console_skip, vo_console_ended;
#ifdef _WIN32
static volatile LONG vo_console_reader;
#else
static unsigned char vo_console_reader;
#endif
static int64_t vo4ConsoleBegin(void *control) {
#ifdef _WIN32
    if (InterlockedCompareExchange(&vo_console_reader, 1, 0)) return 0;
#else
    if (__atomic_test_and_set(&vo_console_reader, __ATOMIC_ACQUIRE)) return 0;
#endif
    unsigned char *state = control;
    state[1] = vo_console_skip;
    state[2] = vo_console_ended;
    return 1;
}
static void vo4ConsoleEnd(void *control) {
    unsigned char *state = control;
    if (state[0] <= VO4_LINE_MORE && state[1] <= 1 && state[2] <= 1) {
        vo_console_skip = state[1];
        vo_console_ended = state[2];
    }
#ifdef _WIN32
    InterlockedExchange(&vo_console_reader, 0);
#else
    __atomic_clear(&vo_console_reader, __ATOMIC_RELEASE);
#endif
}

static int64_t vo_console_read(void *data, int64_t start, int64_t size, void *control, VoConsoleJob *job) {
    if (!control || start < 0 || size < start || (uint64_t)size > SIZE_MAX || (!data && size))
        return -EINVAL;
    unsigned char *bytes = data, *state = control;
    int64_t used = start;
    state[0] = VO4_LINE_MORE;
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode)) {
        int high_surrogate = 0;
#ifdef VO4_READINESS
        high_surrogate = vo_line.high;
#endif
        if (state[2]) { state[0] = VO4_LINE_END; return used; }
        for (;;) {
            if (size - used < 4 || vo_console_stopped(job)) return used;
            WCHAR unit = 0;
            DWORD received = 0;
            if (!ReadConsoleW(input, &unit, 1, &received, NULL)) {
                DWORD code = GetLastError();
                if (vo_console_stopped(job)) return used;
                return -(int64_t)(code ? code : ERROR_READ_FAULT);
            }
#ifdef VO4_READINESS
            vo_line.high = 0;
#endif
            if (!received && vo_console_stopped(job)) return used;
            /* A CR finishes this line immediately. Only the next read
               may consume its optional LF, including after invalid UTF-16. */
            if (state[1]) {
                state[1] = 0;
                if (received && unit == L'\n') continue;
            }
            int at_end = !received || unit == 0x1a;
            if (unit == 0x1a) state[2] = 1;
            if (at_end || unit == L'\r' || unit == L'\n') {
                state[1] = unit == L'\r';
                state[0] = high_surrogate ? VO4_LINE_INVALID : at_end ? VO4_LINE_END : VO4_LINE_COMPLETE;
                return used;
            }
            if (!high_surrogate && unit >= 0xd800 && unit <= 0xdbff) {
                high_surrogate = unit;
#ifdef VO4_READINESS
                vo_line.high = unit;
#endif
                continue;
            }
            WCHAR pair[2] = {high_surrogate ? (WCHAR)high_surrogate : unit, unit};
            int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, pair, high_surrogate ? 2 : 1,
                                            (char *)bytes + used, 4, NULL, NULL);
            if (!count || (high_surrogate && (unit < 0xdc00 || unit > 0xdfff))) {
                state[0] = VO4_LINE_INVALID;
                return used;
            }
            used += count;
            high_surrogate = 0;
        }
    }
    errno = 0;
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) return -(errno ? errno : EIO);
#endif
    errno = 0;
    while (used < size) {
#ifdef VO4_READINESS
        /* Share descriptor reads between both APIs. Stdio read-ahead
           would hide the following line from a readiness wait. */
        if (vo_console_stopped(job)) return used;
        unsigned char byte;
#ifdef _WIN32
        DWORD received = 0;
        if (!ReadFile(input, &byte, 1, &received, NULL)) {
            DWORD code = GetLastError();
            if (vo_console_stopped(job)) return used;
            if (code != ERROR_BROKEN_PIPE && code != ERROR_HANDLE_EOF)
                return -(int64_t)(code ? code : ERROR_READ_FAULT);
            received = 0;
        }
#else
        if (job) {
            int error = vo_console_wait(job, STDIN_FILENO, POLLIN);
            if (error == ECANCELED) return used;
            if (error) return -error;
        }
        ssize_t received = read(STDIN_FILENO, &byte, 1);
        if (received < 0 && errno == EINTR) continue;
        if (received < 0) return -errno;
#endif
        if (!received) { state[0] = VO4_LINE_END; break; }
#else
        int byte = fgetc(stdin);
        if (byte == EOF) {
            if (ferror(stdin)) return -(errno ? errno : EIO);
            state[0] = VO4_LINE_END;
            break;
        }
#endif
        if (byte == '\n') {
            if (used && bytes[used - 1] == '\r') --used;
            state[0] = VO4_LINE_COMPLETE;
            break;
        }
        bytes[used++] = (unsigned char)byte;
    }
    return used;
}


static int64_t vo4ConsoleRead(void *data, int64_t start, int64_t size, void *control) {
#ifdef VO4_READINESS
    if (vo_line.bytes && start >= 0 && start <= vo_line.count && size >= start && data && control) {
        int64_t end = vo_line.count < size ? vo_line.count : size;
        memcpy((uint8_t *)data + start, vo_line.bytes + start, (size_t)(end - start));
        if (end < vo_line.count) { *(uint8_t *)control = VO4_LINE_MORE; return end; }
        start = end;
        int done = vo_line.complete, status = vo_line.status;
        free(vo_line.bytes);
        vo_line.bytes = NULL;
        vo_line.count = vo_line.capacity = vo_line.complete = 0;
        if (done) { *(uint8_t *)control = (uint8_t)status; return end; }
    }
#endif
    return vo_console_read(data, start, size, control, NULL);
}

#ifdef VO4_READINESS
#ifndef VO4_STREAM_BYTES
#define VO4_STREAM_BYTES (16 * 1024 * 1024)
#endif
static void vo_console_collect(VoConsoleJob *job) {
    while (!vo_line.complete && !vo_console_stopped(job)) {
        if (vo_line.capacity - vo_line.count < 4) {
            int64_t size = vo_line.capacity ? vo_line.capacity : 4096;
            if (vo_line.capacity && size <= INT64_MAX / 2) size *= 2;
            if ((uint64_t)size > VO4_STREAM_BYTES) size = VO4_STREAM_BYTES;
            if (size - vo_line.count < 4 || !vo4_ready_reserve(job->id, (size_t)(size - vo_line.capacity))) {
                job->busy = 1;
                return;
            }
            uint8_t *bytes = malloc((size_t)size);
            if (!bytes) { job->oom = 1; return; }
            if (vo_line.count) memcpy(bytes, vo_line.bytes, (size_t)vo_line.count);
            free(vo_line.bytes);
            vo_line.bytes = bytes;
            vo_line.capacity = size;
        }
        int64_t n = vo_console_read(vo_line.bytes, vo_line.count, vo_line.capacity, job->state, job);
        if (n < 0) { job->error = -n; return; }
        vo_line.count = n;
        vo_line.status = job->state[0];
        vo_line.complete = vo_line.status != VO4_LINE_MORE;
    }
}

/* Do not queue behind another blocked writer or race a readiness check. */
static unsigned char vo_console_writing[2];
#ifndef _WIN32
static int vo_console_output(VoConsoleJob *job) {
    int fd = job->stream;
    int error = 0;
#ifdef __APPLE__
    int prior = fcntl(fd, F_GETNOSIGPIPE);
    if (!prior && fcntl(fd, F_SETNOSIGPIPE, 1)) error = errno;
#else
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    error = pthread_sigmask(SIG_BLOCK, &mask, NULL);
#endif
    /* This dedicated thread exits with SIGPIPE blocked. Do not let stdio
       retain a failed message and replay it during process shutdown. */
    for (int64_t at = 0; !error && at < job->length;) {
        error = vo_console_wait(job, fd, POLLOUT);
        if (error) break;
        size_t n = job->length - at > 512 ? 512 : (size_t)(job->length - at);
        ssize_t sent = write(fd, job->output + at, n);
        if (sent < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (sent <= 0) { error = sent ? errno : EIO; break; }
        at += sent;
    }
#ifdef __APPLE__
    if (!prior && fcntl(fd, F_SETNOSIGPIPE, 0) && !error) error = errno;
#endif
    return error;
}
#endif

#ifdef _WIN32
static DWORD WINAPI vo_console_run(void *arg) {
#else
static void *vo_console_run(void *arg) {
#endif
    VoConsoleJob *job = arg;
    if (!job->stream) vo_console_collect(job);
    else {
        unsigned char *busy = &vo_console_writing[job->stream - 1];
        if (__atomic_test_and_set(busy, __ATOMIC_ACQUIRE)) job->busy = 1;
        else {
#ifdef _WIN32
            job->error = vo_console_write(job->output, job->length, job->stream == 2, job);
#else
            job->error = vo_console_output(job);
#endif
            __atomic_clear(busy, __ATOMIC_RELEASE);
        }
    }
    vo4_ready_notify(job->id);
    return 0;
}

static void vo_console_stop(VoConsoleJob *job) {
    if (!job->running) return;
    __atomic_store_n(&job->stop, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
    /* Cancellation can race the gap before a synchronous call starts.
       Retry only during withdrawal, targeting this private thread. */
    DWORD status;
    while ((status = WaitForSingleObject(job->thread, 0)) == WAIT_TIMEOUT) {
        CancelSynchronousIo(job->thread);
        status = WaitForSingleObject(job->thread, 5);
        if (status != WAIT_TIMEOUT) break;
    }
    if (status != WAIT_OBJECT_0) abort();
    if (!CloseHandle(job->thread)) vo4_ready_report("VO4 console thread close failed (code ", GetLastError());
#else
    ssize_t sent;
    do { sent = write(job->wake[1], "x", 1); } while (sent < 0 && errno == EINTR);
    if (close(job->wake[1])) vo4_ready_report("VO4 console wake close failed (code ", errno);
    if (pthread_join(job->thread, NULL)) abort();
    if (close(job->wake[0])) vo4_ready_report("VO4 console wait close failed (code ", errno);
#endif
    job->running = 0;
}

static uint8_t *vo4ConsoleCreate(void) {
    VoConsoleJob *job = calloc(1, sizeof *job);
    if (!job) vo4_ready_oom();
    return (uint8_t *)job;
}
static void vo4ConsoleDrop(uint8_t *handle) {
    VoConsoleJob *job = (VoConsoleJob *)handle;
    if (!job) return;
    vo_console_stop(job);
    if (job->reader) vo4ConsoleEnd(job->state);
    free(job->output);
    free(job);
}
static void vo4ConsoleStage(void *handle, const void *data, int64_t size, int64_t stream) {
    VoConsoleJob *job = handle;
    if (stream < 1 || stream > 2 || size < 0 || (uint64_t)size > SIZE_MAX || (!data && size)) {
        job->error = EINVAL;
        return;
    }
    job->stream = (int)stream;
    job->length = size;
    if (size) {
        job->output = malloc((size_t)size);
        if (!job->output) vo4_ready_oom();
        memcpy(job->output, data, (size_t)size);
    }
}
static int64_t vo4ConsoleArm(uint8_t *handle, uint64_t id) {
    VoConsoleJob *job = (VoConsoleJob *)handle;
    if (!id) {
        vo_console_stop(job);
        return job->busy ? -1 : job->error ? -1 - job->error : 0;
    }
    if (job->error) return -1 - job->error;
    if (!job->stream) {
        static Vo4ReadyCleanup cleanup;
        if (!vo4ConsoleBegin(job->state)) return -1;
        job->reader = 1;
        vo4_ready_cleanup(&cleanup, vo_console_clear);
    }
    size_t bytes = (size_t)(job->stream ? job->length : vo_line.capacity);
    if (bytes && !vo4_ready_reserve(id, bytes)) return -1;
    job->id = id;
#ifdef _WIN32
    job->thread = CreateThread(NULL, 0, vo_console_run, job, 0, NULL);
    if (!job->thread) return -1 - (int64_t)GetLastError();
#else
#ifdef __APPLE__
    if (pipe(job->wake)) return -1 - errno;
    int error = (fcntl(job->wake[0], F_SETFD, FD_CLOEXEC) ||
                 fcntl(job->wake[1], F_SETFD, FD_CLOEXEC)) ? errno : 0;
#else
    if (pipe2(job->wake, O_CLOEXEC)) return -1 - errno;
    int error = 0;
#endif
    if (!error) error = pthread_create(&job->thread, NULL, vo_console_run, job);
    if (error) {
        close(job->wake[0]); close(job->wake[1]);
        return -1 - error;
    }
#endif
    job->running = 1;
    return 0;
}
static int64_t vo4ConsoleTake(void *handle, void *data, int64_t size) {
    VoConsoleJob *job = handle;
    if (job->oom) vo4_ready_oom();
    uint8_t *bytes = data;
    bytes[0] = (uint8_t)vo_line.status;
    if (size > vo_line.count && vo_line.count)
        memcpy(bytes + 1, vo_line.bytes, (size_t)vo_line.count);
    return vo_line.count;
}
static void vo4ConsoleCommit(void *handle) {
    (void)handle;
    vo_console_clear();
}
#endif
#endif
