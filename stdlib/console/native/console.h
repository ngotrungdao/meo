/* Host streams are borrowed. Async tasks own their native wait and output copy. */
#ifndef VO4_STD_CONSOLE_H
#define VO4_STD_CONSOLE_H
#ifndef _WIN32
#ifdef __APPLE__
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#elif !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#endif

typedef struct VoConsoleJob VoConsoleJob;
#ifdef VO4_READINESS
typedef struct {
    VoConsoleJob *job;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
    int wake[2];
#endif
} VoConsoleWorker;
struct VoConsoleJob {
    uint64_t id;
    uint8_t *output;
    int64_t length, error, progress;
    int stream, reader, stop, oom, busy;
    uint8_t state[3];
    VoConsoleWorker *worker;
};
static int vo_console_stopped(VoConsoleJob *job) {
    return job && __atomic_load_n(&job->stop, __ATOMIC_ACQUIRE);
}
#ifndef _WIN32
static int vo_console_wait(VoConsoleJob *job, int fd, short events) {
    struct pollfd fds[] = {{job->worker->wake[0], POLLIN, 0}, {fd, events, 0}};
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

// vo4:auto
/* The caller lends validated UTF-8. Flush older host output before the
   synchronous handoff. Never place this message in a stdio buffer. */
static int64_t vo_console_write(const void *data, int64_t count, int64_t to_error,
                                VoConsoleJob *job, int64_t *progress) {
    *progress = 0;
    if (count < 0 || (uint64_t)count > SIZE_MAX || (!data && count)) return EINVAL;
    const char *bytes = data;
    FILE *stream = to_error ? stderr : stdout;
#ifdef _WIN32
    errno = 0;
    if (fflush(stream)) return errno ? errno : EIO;
    /* A write-only CRT handle to CONOUT$ cannot answer GetConsoleMode.
       Use the console handle for Unicode and the CRT descriptor for files. */
    HANDLE handle = GetStdHandle(to_error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    int terminal = handle && handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode);
    if (!terminal) {
        int fd = _fileno(stream);
        if (fd < 0) return EBADF;
        handle = (HANDLE)_get_osfhandle(fd);
        if (handle == INVALID_HANDLE_VALUE) return EBADF;
    }
    for (size_t start = 0; start < (size_t)count;) {
        /* Map each completed host unit to a source byte boundary. A high
           surrogate or inserted CR alone has no resumable input offset. */
        uint16_t boundary[512];
        union { WCHAR wide[512]; char raw[512]; } out;
        DWORD units = 0;
        size_t end = start;
        while (end < (size_t)count && units <= 510 && end - start < 512) {
            unsigned char ch = (unsigned char)bytes[end];
            if (terminal) {
                unsigned width = ch < 0x80 ? 1 : ch < 0xe0 ? 2 : ch < 0xf0 ? 3 : 4;
                if (width > (size_t)count - end) return EILSEQ;
                if (width == 4) boundary[units++] = UINT16_MAX;
                end += width;
            } else {
                if (ch == '\n') {
                    out.raw[units] = '\r';
                    boundary[units++] = UINT16_MAX;
                }
                out.raw[units] = bytes[end++];
            }
            boundary[units++] = (uint16_t)(end - start);
        }
        if (terminal && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes + start,
                                            (int)(end - start), out.wide, 512) != (int)units)
            return ERROR_NO_UNICODE_TRANSLATION;
        for (DWORD at = 0; at < units;) {
            if (vo_console_stopped(job)) return ERROR_OPERATION_ABORTED;
            DWORD n = 0;
            BOOL ok = terminal ? WriteConsoleW(handle, out.wide + at, units - at, &n, NULL)
                               : WriteFile(handle, out.raw + at, units - at, &n, NULL);
            if (!ok || !n || n > units - at) {
                DWORD error = ok ? ERROR_WRITE_FAULT : GetLastError();
                if (n) *progress = -1;
                return error ? error : ERROR_WRITE_FAULT;
            }
            at += n;
            uint16_t consumed = boundary[at - 1];
            *progress = consumed == UINT16_MAX ? -1 : (int64_t)start + consumed;
        }
        start = end;
    }
    return 0;
#else
    int fd = fileno(stream);
    if (fd < 0) return EBADF;
    int error = 0;
#ifdef __APPLE__
    int prior = fcntl(fd, F_GETNOSIGPIPE);
    if (prior < 0 || (!prior && fcntl(fd, F_SETNOSIGPIPE, 1))) return errno;
#else
    sigset_t mask, old, pending;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    error = pthread_sigmask(SIG_BLOCK, &mask, &old);
    if (error) return error;
    int had_pipe = sigpending(&pending) || sigismember(&pending, SIGPIPE);
#endif
    errno = 0;
    if (!job && fflush(stream)) error = errno ? errno : EIO;
    while (!error && *progress < count) {
#ifdef VO4_READINESS
        if (job && (error = vo_console_wait(job, fd, POLLOUT))) break;
#endif
        size_t left = (size_t)(count - *progress);
        size_t limit = job ? 512 : 65536;
        size_t n = left < limit ? left : limit;
        ssize_t sent = write(fd, bytes + *progress, n);
        if (sent < 0 && (errno == EINTR || (job && errno == EAGAIN))) continue;
        if (sent <= 0) { error = sent && errno ? errno : EIO; break; }
        if ((size_t)sent > n) { *progress = -1; error = EIO; break; }
        *progress += sent;
    }
#ifdef __APPLE__
    if (!prior && fcntl(fd, F_SETNOSIGPIPE, 0) && !error) error = errno;
#else
    /* Consume only a new broken-pipe notification before restoring the
       caller's signal mask. Never change the process signal disposition. */
    if (error == EPIPE && !had_pipe && !sigpending(&pending) && sigismember(&pending, SIGPIPE)) {
        struct timespec zero = {0};
        while (sigtimedwait(&mask, NULL, &zero) < 0 && errno == EINTR) {}
    }
    int restored = pthread_sigmask(SIG_SETMASK, &old, NULL);
    if (!error) error = restored;
#endif
    return error;
#endif
}

// vo4:end
// vo4:auto
/* The private staging copy is dead after the synchronous call. Reuse its
   first eight bytes on failure, without a second allocation or shared state. */
static int64_t vo4ConsoleWrite(void *data, int64_t count, int64_t capacity, int64_t to_error) {
    if (!data || capacity < 8 || count > capacity) return EINVAL;
    int64_t progress;
    int64_t error = vo_console_write(data, count, to_error, NULL, &progress);
    if (error) memcpy(data, &progress, sizeof progress);
    return error;
}
static int64_t vo4ConsoleWritten(const void *data, int64_t capacity) {
    int64_t progress = -1;
    if (data && capacity >= 8) memcpy(&progress, data, sizeof progress);
    return progress;
}

// vo4:end
// vo4:auto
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


// vo4:end
// vo4:auto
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

// vo4:end
// vo4:auto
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

/* At most one native call per stream. Workers are interchangeable and
   never hold the pool lock during host I/O or scheduler notification. */
static VoConsoleWorker vo_console_workers[3];
static int vo_console_count, vo_console_closing;
#ifdef _WIN32
static SRWLOCK vo_console_mutex = SRWLOCK_INIT;
static CONDITION_VARIABLE vo_console_changed = CONDITION_VARIABLE_INIT;
static void vo_console_lock(void) { AcquireSRWLockExclusive(&vo_console_mutex); }
static void vo_console_unlock(void) { ReleaseSRWLockExclusive(&vo_console_mutex); }
static void vo_console_signal(void) { WakeAllConditionVariable(&vo_console_changed); }
static void vo_console_sleep(DWORD ms) {
    if (!SleepConditionVariableSRW(&vo_console_changed, &vo_console_mutex, ms, 0) &&
        GetLastError() != ERROR_TIMEOUT) abort();
}
static DWORD WINAPI vo_console_run(void *arg) {
#else
static pthread_mutex_t vo_console_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vo_console_changed = PTHREAD_COND_INITIALIZER;
static void vo_console_lock(void) { pthread_mutex_lock(&vo_console_mutex); }
static void vo_console_unlock(void) { pthread_mutex_unlock(&vo_console_mutex); }
static void vo_console_signal(void) { pthread_cond_broadcast(&vo_console_changed); }
static void vo_console_sleep(void) { pthread_cond_wait(&vo_console_changed, &vo_console_mutex); }
static void *vo_console_run(void *arg) {
#endif
    VoConsoleWorker *worker = arg;
    vo_console_lock();
    for (;;) {
        while (!worker->job && !vo_console_closing) {
#ifdef _WIN32
            vo_console_sleep(INFINITE);
#else
            vo_console_sleep();
#endif
        }
        VoConsoleJob *job = worker->job;
        if (!job) break;
        uint64_t id = job->id;
        vo_console_unlock();
        if (!job->stream) vo_console_collect(job);
        else job->error = vo_console_write(job->output, job->length, job->stream == 2, job, &job->progress);
        vo_console_lock();
#ifndef _WIN32
        /* Withdrawal posts exactly one byte under this lock. Consume it
           even if cancellation raced completion before the next poll. */
        if (vo_console_stopped(job)) {
            char byte;
            ssize_t n;
            do { n = read(worker->wake[0], &byte, 1); } while (n < 0 && errno == EINTR);
            if (n != 1) abort();
        }
#endif
        worker->job = NULL;
        vo_console_signal();
        vo_console_unlock();
        vo4_ready_notify(id);
        vo_console_lock();
    }
    vo_console_unlock();
    return 0;
}

static int64_t vo_console_start(VoConsoleWorker *worker) {
#ifdef _WIN32
    worker->thread = CreateThread(NULL, 0, vo_console_run, worker, 0, NULL);
    if (!worker->thread) return -1 - (int64_t)GetLastError();
#else
#ifdef __APPLE__
    if (pipe(worker->wake)) return -1 - errno;
    int error = (fcntl(worker->wake[0], F_SETFD, FD_CLOEXEC) ||
                 fcntl(worker->wake[1], F_SETFD, FD_CLOEXEC)) ? errno : 0;
#else
    if (pipe2(worker->wake, O_CLOEXEC)) return -1 - errno;
    int error = 0;
#endif
    if (!error) error = pthread_create(&worker->thread, NULL, vo_console_run, worker);
    if (error) {
        close(worker->wake[0]); close(worker->wake[1]);
        return -1 - error;
    }
#endif
    return 0;
}

static void vo_console_shutdown(void) {
    vo_console_lock();
    vo_console_closing = 1;
    vo_console_signal();
    vo_console_unlock();
    for (int i = 0; i < vo_console_count; ++i) {
        VoConsoleWorker *worker = &vo_console_workers[i];
#ifdef _WIN32
        if (WaitForSingleObject(worker->thread, INFINITE) != WAIT_OBJECT_0) abort();
        if (!CloseHandle(worker->thread)) vo4_ready_report("VO4 console thread close failed (code ", GetLastError());
#else
        if (pthread_join(worker->thread, NULL)) abort();
        for (int j = 0; j < 2; ++j)
            if (close(worker->wake[j])) vo4_ready_report("VO4 console wake close failed (code ", errno);
#endif
    }
    vo_console_count = vo_console_closing = 0;
    vo_console_clear();
}

static void vo_console_stop(VoConsoleJob *job) {
    VoConsoleWorker *worker = job->worker;
    if (!worker) return;
    vo_console_lock();
    if (worker->job == job) {
        __atomic_store_n(&job->stop, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
        /* Never interrupt a later job on the same thread. */
        while (worker->job == job) {
            CancelSynchronousIo(worker->thread);
            vo_console_sleep(5);
        }
#else
        ssize_t n;
        do { n = write(worker->wake[1], "x", 1); } while (n < 0 && errno == EINTR);
        if (n != 1) abort();
        while (worker->job == job) vo_console_sleep();
#endif
    }
    job->worker = NULL;
    vo_console_unlock();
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
    static Vo4ReadyCleanup cleanup;
    vo4_ready_cleanup(&cleanup, vo_console_shutdown);
    if (!job->stream) {
        if (!vo4ConsoleBegin(job->state)) return -1;
        job->reader = 1;
    }
    size_t bytes = (size_t)(job->stream ? job->length : vo_line.capacity);
    if (bytes && !vo4_ready_reserve(id, bytes)) return -1;
    if (!job->stream && vo_line.complete) {
        vo4_ready_notify(id);
        return 0;
    }
    vo_console_lock();
    VoConsoleWorker *idle = NULL;
    for (int i = 0; i < vo_console_count; ++i) {
        VoConsoleWorker *worker = &vo_console_workers[i];
        if (!worker->job) idle = worker;
        else if (worker->job->stream == job->stream) {
            vo_console_unlock();
            return -1;
        }
    }
    if (!idle) {
        idle = &vo_console_workers[vo_console_count];
        int64_t error = vo_console_start(idle);
        if (error) { vo_console_unlock(); return error; }
        ++vo_console_count;
    }
    job->id = id;
    job->worker = idle;
    idle->job = job;
    vo_console_signal();
    vo_console_unlock();
    return 0;
}
/* waitReady has withdrawn the worker before the caller inspects progress. */
static int64_t vo4ConsoleProgress(void *handle) {
    return ((VoConsoleJob *)handle)->progress;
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
// vo4:end
#endif
