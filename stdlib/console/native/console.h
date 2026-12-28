/* Host streams are borrowed. Async tasks own their native wait and output copy. */
#ifndef MEO_STD_CONSOLE_H
#define MEO_STD_CONSOLE_H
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

typedef struct MeoConsoleJob MeoConsoleJob;
#ifdef MEO_READINESS
typedef struct {
    MeoConsoleJob *job;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
    int wake[2];
#endif
} MeoConsoleWorker;
struct MeoConsoleJob {
    uint64_t id;
    uint8_t *output;
    int64_t length, error, progress;
    int stream, reader, stop, oom, busy;
    uint8_t state[3];
    MeoConsoleWorker *worker;
};
static int meo_console_stopped(MeoConsoleJob *job) {
    return job && __atomic_load_n(&job->stop, __ATOMIC_ACQUIRE);
}
#ifndef _WIN32
static int meo_console_wait(MeoConsoleJob *job, int fd, short events) {
    struct pollfd fds[] = {{job->worker->wake[0], POLLIN, 0}, {fd, events, 0}};
    int n;
    do { n = poll(fds, 2, -1); } while (n < 0 && errno == EINTR);
    if (n < 0) return errno;
    return fds[0].revents || meo_console_stopped(job) ? ECANCELED : 0;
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
} meo_line;
static void meo_console_clear(void) {
    free(meo_line.bytes);
    memset(&meo_line, 0, sizeof meo_line);
}
#else
#define meo_console_stopped(job) 0
#endif

// meo:auto
/* The caller lends validated UTF-8. Flush older host output before the
   synchronous handoff. Never place this message in a stdio buffer. */
static int64_t meo_console_write(const void *data, int64_t count, int64_t to_error,
                                MeoConsoleJob *job, int64_t *progress) {
    *progress = 0;
    if (count < 0 || (uint64_t)count > SIZE_MAX || (!data && count)) return EINVAL;
    const char *bytes = data;
    /* Mode 2 preserves LF on redirected stdout. */
    FILE *stream = to_error == 1 ? stderr : stdout;
#ifdef _WIN32
    errno = 0;
    if (fflush(stream)) return errno ? errno : EIO;
    /* A write-only CRT handle to CONOUT$ cannot answer GetConsoleMode.
       Use the console handle for Unicode and the CRT descriptor for files. */
    HANDLE handle = GetStdHandle(to_error == 1 ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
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
                if (to_error != 2 && ch == '\n') {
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
            if (meo_console_stopped(job)) return ERROR_OPERATION_ABORTED;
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
#ifdef MEO_READINESS
        if (job && (error = meo_console_wait(job, fd, POLLOUT))) break;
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

// meo:end
// meo:auto
/* The private staging copy is dead after the synchronous call. Reuse its
   first eight bytes on failure, without a second allocation or shared state. */
static int64_t meoConsoleWrite(void *data, int64_t count, int64_t capacity, int64_t to_error) {
    if (!data || capacity < 8 || count > capacity) return EINVAL;
    int64_t progress;
    int64_t error = meo_console_write(data, count, to_error, NULL, &progress);
    if (error) memcpy(data, &progress, sizeof progress);
    return error;
}
static int64_t meoConsoleWritten(const void *data, int64_t capacity) {
    int64_t progress = -1;
    if (data && capacity >= 8) memcpy(&progress, data, sizeof progress);
    return progress;
}

// meo:end
// meo:auto
enum { MEO_LINE_COMPLETE, MEO_LINE_END, MEO_LINE_INVALID, MEO_LINE_MORE };

/* Stdin and the pending Windows LF belong to the process. Keep one
   reader through all chunks, including after task cancellation. */
static unsigned char meo_console_skip, meo_console_ended;
#ifdef _WIN32
static volatile LONG meo_console_reader;
#else
static unsigned char meo_console_reader;
#endif
static int64_t meoConsoleBegin(void *control) {
#ifdef _WIN32
    if (InterlockedCompareExchange(&meo_console_reader, 1, 0)) return 0;
#else
    if (__atomic_test_and_set(&meo_console_reader, __ATOMIC_ACQUIRE)) return 0;
#endif
    unsigned char *state = control;
    state[1] = meo_console_skip;
    state[2] = meo_console_ended;
    return 1;
}
static void meoConsoleEnd(void *control) {
    unsigned char *state = control;
    if (state[0] <= MEO_LINE_MORE && state[1] <= 1 && state[2] <= 1) {
        meo_console_skip = state[1];
        meo_console_ended = state[2];
    }
#ifdef _WIN32
    InterlockedExchange(&meo_console_reader, 0);
#else
    __atomic_clear(&meo_console_reader, __ATOMIC_RELEASE);
#endif
}

static int64_t meo_console_read(void *data, int64_t start, int64_t size, void *control, MeoConsoleJob *job) {
    if (!control || start < 0 || size < start || (uint64_t)size > SIZE_MAX || (!data && size))
        return -EINVAL;
    unsigned char *bytes = data, *state = control;
    int64_t used = start;
    state[0] = MEO_LINE_MORE;
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode)) {
        int high_surrogate = 0;
#ifdef MEO_READINESS
        high_surrogate = meo_line.high;
#endif
        if (state[2]) { state[0] = MEO_LINE_END; return used; }
        for (;;) {
            if (size - used < 4 || meo_console_stopped(job)) return used;
            WCHAR unit = 0;
            DWORD received = 0;
            if (!ReadConsoleW(input, &unit, 1, &received, NULL)) {
                DWORD code = GetLastError();
                if (meo_console_stopped(job)) return used;
                return -(int64_t)(code ? code : ERROR_READ_FAULT);
            }
#ifdef MEO_READINESS
            meo_line.high = 0;
#endif
            if (!received && meo_console_stopped(job)) return used;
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
                state[0] = high_surrogate ? MEO_LINE_INVALID : at_end ? MEO_LINE_END : MEO_LINE_COMPLETE;
                return used;
            }
            if (!high_surrogate && unit >= 0xd800 && unit <= 0xdbff) {
                high_surrogate = unit;
#ifdef MEO_READINESS
                meo_line.high = unit;
#endif
                continue;
            }
            WCHAR pair[2] = {high_surrogate ? (WCHAR)high_surrogate : unit, unit};
            int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, pair, high_surrogate ? 2 : 1,
                                            (char *)bytes + used, 4, NULL, NULL);
            if (!count || (high_surrogate && (unit < 0xdc00 || unit > 0xdfff))) {
                state[0] = MEO_LINE_INVALID;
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
#ifdef MEO_READINESS
        /* Share descriptor reads between both APIs. Stdio read-ahead
           would hide the following line from a readiness wait. */
        if (meo_console_stopped(job)) return used;
        unsigned char byte;
#ifdef _WIN32
        DWORD received = 0;
        if (!ReadFile(input, &byte, 1, &received, NULL)) {
            DWORD code = GetLastError();
            if (meo_console_stopped(job)) return used;
            if (code != ERROR_BROKEN_PIPE && code != ERROR_HANDLE_EOF)
                return -(int64_t)(code ? code : ERROR_READ_FAULT);
            received = 0;
        }
#else
        if (job) {
            int error = meo_console_wait(job, STDIN_FILENO, POLLIN);
            if (error == ECANCELED) return used;
            if (error) return -error;
        }
        ssize_t received = read(STDIN_FILENO, &byte, 1);
        if (received < 0 && errno == EINTR) continue;
        if (received < 0) return -errno;
#endif
        if (!received) { state[0] = MEO_LINE_END; break; }
#else
        int byte = fgetc(stdin);
        if (byte == EOF) {
            if (ferror(stdin)) return -(errno ? errno : EIO);
            state[0] = MEO_LINE_END;
            break;
        }
#endif
        if (byte == '\n') {
            if (used && bytes[used - 1] == '\r') --used;
            state[0] = MEO_LINE_COMPLETE;
            break;
        }
        bytes[used++] = (unsigned char)byte;
    }
    return used;
}


// meo:end
// meo:auto
static int64_t meoConsoleRead(void *data, int64_t start, int64_t size, void *control) {
#ifdef MEO_READINESS
    if (meo_line.bytes && start >= 0 && start <= meo_line.count && size >= start && data && control) {
        int64_t end = meo_line.count < size ? meo_line.count : size;
        memcpy((uint8_t *)data + start, meo_line.bytes + start, (size_t)(end - start));
        if (end < meo_line.count) { *(uint8_t *)control = MEO_LINE_MORE; return end; }
        start = end;
        int done = meo_line.complete, status = meo_line.status;
        free(meo_line.bytes);
        meo_line.bytes = NULL;
        meo_line.count = meo_line.capacity = meo_line.complete = 0;
        if (done) { *(uint8_t *)control = (uint8_t)status; return end; }
    }
#endif
    return meo_console_read(data, start, size, control, NULL);
}

// meo:end
// meo:auto
#ifdef MEO_READINESS
#ifndef MEO_STREAM_BYTES
#define MEO_STREAM_BYTES (16 * 1024 * 1024)
#endif
static void meo_console_collect(MeoConsoleJob *job) {
    while (!meo_line.complete && !meo_console_stopped(job)) {
        if (meo_line.capacity - meo_line.count < 4) {
            int64_t size = meo_line.capacity ? meo_line.capacity : 4096;
            if (meo_line.capacity && size <= INT64_MAX / 2) size *= 2;
            if ((uint64_t)size > MEO_STREAM_BYTES) size = MEO_STREAM_BYTES;
            if (size - meo_line.count < 4 || !meo_ready_reserve(job->id, (size_t)(size - meo_line.capacity))) {
                job->busy = 1;
                return;
            }
            uint8_t *bytes = malloc((size_t)size);
            if (!bytes) { job->oom = 1; return; }
            if (meo_line.count) memcpy(bytes, meo_line.bytes, (size_t)meo_line.count);
            free(meo_line.bytes);
            meo_line.bytes = bytes;
            meo_line.capacity = size;
        }
        int64_t n = meo_console_read(meo_line.bytes, meo_line.count, meo_line.capacity, job->state, job);
        if (n < 0) { job->error = -n; return; }
        meo_line.count = n;
        meo_line.status = job->state[0];
        meo_line.complete = meo_line.status != MEO_LINE_MORE;
    }
}

/* At most one native call per stream. Workers are interchangeable and
   never hold the pool lock during host I/O or scheduler notification. */
static MeoConsoleWorker meo_console_workers[3];
static int meo_console_count, meo_console_closing;
#ifdef _WIN32
static SRWLOCK meo_console_mutex = SRWLOCK_INIT;
static CONDITION_VARIABLE meo_console_changed = CONDITION_VARIABLE_INIT;
static void meo_console_lock(void) { AcquireSRWLockExclusive(&meo_console_mutex); }
static void meo_console_unlock(void) { ReleaseSRWLockExclusive(&meo_console_mutex); }
static void meo_console_signal(void) { WakeAllConditionVariable(&meo_console_changed); }
static void meo_console_sleep(DWORD ms) {
    if (!SleepConditionVariableSRW(&meo_console_changed, &meo_console_mutex, ms, 0) &&
        GetLastError() != ERROR_TIMEOUT) abort();
}
static DWORD WINAPI meo_console_run(void *arg) {
#else
static pthread_mutex_t meo_console_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t meo_console_changed = PTHREAD_COND_INITIALIZER;
static void meo_console_lock(void) { pthread_mutex_lock(&meo_console_mutex); }
static void meo_console_unlock(void) { pthread_mutex_unlock(&meo_console_mutex); }
static void meo_console_signal(void) { pthread_cond_broadcast(&meo_console_changed); }
static void meo_console_sleep(void) { pthread_cond_wait(&meo_console_changed, &meo_console_mutex); }
static void *meo_console_run(void *arg) {
#endif
    MeoConsoleWorker *worker = arg;
    meo_console_lock();
    for (;;) {
        while (!worker->job && !meo_console_closing) {
#ifdef _WIN32
            meo_console_sleep(INFINITE);
#else
            meo_console_sleep();
#endif
        }
        MeoConsoleJob *job = worker->job;
        if (!job) break;
        uint64_t id = job->id;
        meo_console_unlock();
        if (!job->stream) meo_console_collect(job);
        else job->error = meo_console_write(job->output, job->length, job->stream == 2, job, &job->progress);
        meo_console_lock();
#ifndef _WIN32
        /* Withdrawal posts exactly one byte under this lock. Consume it
           even if cancellation raced completion before the next poll. */
        if (meo_console_stopped(job)) {
            char byte;
            ssize_t n;
            do { n = read(worker->wake[0], &byte, 1); } while (n < 0 && errno == EINTR);
            if (n != 1) abort();
        }
#endif
        worker->job = NULL;
        meo_console_signal();
        meo_console_unlock();
        meo_ready_notify(id);
        meo_console_lock();
    }
    meo_console_unlock();
    return 0;
}

static int64_t meo_console_start(MeoConsoleWorker *worker) {
#ifdef _WIN32
    worker->thread = CreateThread(NULL, 0, meo_console_run, worker, 0, NULL);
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
    if (!error) error = pthread_create(&worker->thread, NULL, meo_console_run, worker);
    if (error) {
        close(worker->wake[0]); close(worker->wake[1]);
        return -1 - error;
    }
#endif
    return 0;
}

static void meo_console_shutdown(void) {
    meo_console_lock();
    meo_console_closing = 1;
    meo_console_signal();
    meo_console_unlock();
    for (int i = 0; i < meo_console_count; ++i) {
        MeoConsoleWorker *worker = &meo_console_workers[i];
#ifdef _WIN32
        if (WaitForSingleObject(worker->thread, INFINITE) != WAIT_OBJECT_0) abort();
        if (!CloseHandle(worker->thread)) meo_ready_report("MEO console thread close failed (code ", GetLastError());
#else
        if (pthread_join(worker->thread, NULL)) abort();
        for (int j = 0; j < 2; ++j)
            if (close(worker->wake[j])) meo_ready_report("MEO console wake close failed (code ", errno);
#endif
    }
    meo_console_count = meo_console_closing = 0;
    meo_console_clear();
}

static void meo_console_stop(MeoConsoleJob *job) {
    MeoConsoleWorker *worker = job->worker;
    if (!worker) return;
    meo_console_lock();
    if (worker->job == job) {
        __atomic_store_n(&job->stop, 1, __ATOMIC_RELEASE);
#ifdef _WIN32
        /* Never interrupt a later job on the same thread. */
        while (worker->job == job) {
            CancelSynchronousIo(worker->thread);
            meo_console_sleep(5);
        }
#else
        ssize_t n;
        do { n = write(worker->wake[1], "x", 1); } while (n < 0 && errno == EINTR);
        if (n != 1) abort();
        while (worker->job == job) meo_console_sleep();
#endif
    }
    job->worker = NULL;
    meo_console_unlock();
}

static uint8_t *meoConsoleCreate(void) {
    MeoConsoleJob *job = calloc(1, sizeof *job);
    if (!job) meo_ready_oom();
    return (uint8_t *)job;
}
static void meoConsoleDrop(uint8_t *handle) {
    MeoConsoleJob *job = (MeoConsoleJob *)handle;
    if (!job) return;
    meo_console_stop(job);
    if (job->reader) meoConsoleEnd(job->state);
    free(job->output);
    free(job);
}
static void meoConsoleStage(void *handle, const void *data, int64_t size, int64_t stream) {
    MeoConsoleJob *job = handle;
    if (stream < 1 || stream > 2 || size < 0 || (uint64_t)size > SIZE_MAX || (!data && size)) {
        job->error = EINVAL;
        return;
    }
    job->stream = (int)stream;
    job->length = size;
    if (size) {
        job->output = malloc((size_t)size);
        if (!job->output) meo_ready_oom();
        memcpy(job->output, data, (size_t)size);
    }
}
static int64_t meoConsoleArm(uint8_t *handle, uint64_t id) {
    MeoConsoleJob *job = (MeoConsoleJob *)handle;
    if (!id) {
        meo_console_stop(job);
        return job->busy ? -1 : job->error ? -1 - job->error : 0;
    }
    if (job->error) return -1 - job->error;
    static MeoReadyCleanup cleanup;
    meo_ready_cleanup(&cleanup, meo_console_shutdown);
    if (!job->stream) {
        if (!meoConsoleBegin(job->state)) return -1;
        job->reader = 1;
    }
    size_t bytes = (size_t)(job->stream ? job->length : meo_line.capacity);
    if (bytes && !meo_ready_reserve(id, bytes)) return -1;
    if (!job->stream && meo_line.complete) {
        meo_ready_notify(id);
        return 0;
    }
    meo_console_lock();
    MeoConsoleWorker *idle = NULL;
    for (int i = 0; i < meo_console_count; ++i) {
        MeoConsoleWorker *worker = &meo_console_workers[i];
        if (!worker->job) idle = worker;
        else if (worker->job->stream == job->stream) {
            meo_console_unlock();
            return -1;
        }
    }
    if (!idle) {
        idle = &meo_console_workers[meo_console_count];
        int64_t error = meo_console_start(idle);
        if (error) { meo_console_unlock(); return error; }
        ++meo_console_count;
    }
    job->id = id;
    job->worker = idle;
    idle->job = job;
    meo_console_signal();
    meo_console_unlock();
    return 0;
}
/* waitReady has withdrawn the worker before the caller inspects progress. */
static int64_t meoConsoleProgress(void *handle) {
    return ((MeoConsoleJob *)handle)->progress;
}
static int64_t meoConsoleTake(void *handle, void *data, int64_t size) {
    MeoConsoleJob *job = handle;
    if (job->oom) meo_ready_oom();
    uint8_t *bytes = data;
    bytes[0] = (uint8_t)meo_line.status;
    if (size > meo_line.count && meo_line.count)
        memcpy(bytes + 1, meo_line.bytes, (size_t)meo_line.count);
    return meo_line.count;
}
static void meoConsoleCommit(void *handle) {
    (void)handle;
    meo_console_clear();
}
#endif
// meo:end
#endif
