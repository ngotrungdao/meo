/* Compile once normally and once with MEO_FS_BLOCKING_READS. */
#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#define MEO_ASYNC_STREAM 1
#include <assert.h>
#include <stdlib.h>
#include <errno.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#endif

#ifdef __APPLE__
#include <aio.h>
/* Record the terminal reap and simulate rejection before submission. */
static int issued, reaped, rejected;
static int issue(struct aiocb *cb) {
    if (rejected) { errno = EAGAIN; return -1; }
    int rc = aio_read(cb);
    if (!rc) ++issued;
    return rc;
}
static ssize_t reap(struct aiocb *cb) { ++reaped; return aio_return(cb); }
#define aio_read issue
#define aio_return reap
#endif
#include "../../../../stdlib/filesystem/native/filesystem.h"

static int checks, revoked, chunks, total;
static int append(void *sink, const void *data, size_t n) {
    (void)sink;
    if (!n) { ++checks; return !revoked; }
    assert(!revoked);
    const unsigned char *p = data;
    for (size_t i = 0; i < n; ++i) assert(p[i] == (unsigned char)(total + i));
    ++chunks;
    total += (int)n;
    return 1;
}

static int after_first(void *sink, const void *data, size_t n) {
    int ok = append(sink, data, n);
    if (n) revoked = 1;
    return ok;
}

static void run(const char *path, int64_t limit, int stop, int expected) {
    unsigned char state[1024] = {0};
    size_t n = strlen(path), size = n * 3 + 32;
    assert(size <= sizeof state);
    memcpy(state, path, n);
    assert(!meoFsSetLimit(state, size, limit));
    FsAppend callback = stop ? after_first : append;
    checks = chunks = total = revoked = 0;
    assert(!meoFsWorker(state, size, &callback));
    assert(meoFsField(state, 2) == -expected);
    assert(!meoFsField(state, 1));
    if (stop) assert(chunks == 1 && total == 4096);
    else if (!expected) assert(total == 8193);
}

static void cancel_pending(const char *path) {
    FsReader r = {.append = append};
    fs_reader_init(&r);
#ifdef MEO_FS_BLOCKING_READS
    assert(!r.enabled);
#endif
    if (!r.enabled) {
        puts("blocking fallback");
        fs_reader_close(&r);
        return;
    }
    char byte = 0;
    unsigned long error = 0;
    checks = 0;
    revoked = 1;
#ifdef FS_OVERLAPPED_READ
    char name[96];
    snprintf(name, sizeof name, "\\\\.\\pipe\\meo-read-test-%lu", GetCurrentProcessId());
    HANDLE rd = CreateNamedPipeA(name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                 PIPE_REJECT_REMOTE_CLIENTS, 1, 256, 256, 0, NULL);
    assert(rd != INVALID_HANDLE_VALUE);
    HANDLE wr = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    assert(wr != INVALID_HANDLE_VALUE);
    assert(fs_read_some(&r, rd, &byte, 1, &error) == -1 && error == ERROR_OPERATION_ABORTED && checks == 1);
    CloseHandle(wr);
    CloseHandle(rd);
    puts("overlapped read cancelled and reaped");
#elif defined(FS_RING_READ)
    int p[2];
    assert(!pipe(p));
    r.offset = UINT64_MAX;
    assert(fs_read_some(&r, (void *)(uintptr_t)(p[0]+1), &byte, 1, &error) == -1);
    assert(error == ECANCELED && checks == 1);
    assert(write(p[1], "a", 1) == 1);
    revoked = 0;
    assert(fs_read_some(&r, (void *)(uintptr_t)(p[0]+1), &byte, 1, &error) == 1 && byte == 'a');
    close(p[0]); close(p[1]);
    puts("ring read cancelled, both completions drained and ring reused");
#elif defined(FS_AIO_READ)
    int fd = open(path, O_RDONLY);
    assert(fd >= 0);
    void *file = (void *)(uintptr_t)(fd+1);
    int cancelled = 0, base = issued;
    for (int i = 0; i < 64; ++i) {
        int got = fs_read_some(&r, file, &byte, 1, &error);
        if (got == -1 && error == ECANCELED) ++cancelled;
        else assert(got == 1 && byte == 0);
        assert(reaped == issued);
    }
    assert(issued == base + 64);
    printf("AIO reaped 64, cancelled %d, completed %d\n", cancelled, 64 - cancelled);
    rejected = 1;
    revoked = 0;
    assert(fs_read_some(&r, file, &byte, 1, &error) == 1 && !r.enabled);
    rejected = 0;
    close(fd);
#endif
    fs_reader_close(&r);
}

int main(void) {
    const char *path = "meo-r31-probe.bin";
#ifdef _WIN32
    /* MSVCRT lacks the C11 x mode. Keep the exclusive-create check. */
    int fd = _open(path, _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    assert(fd >= 0);
    FILE *f = _fdopen(fd, "wb");
    if (!f) _close(fd);
#else
    FILE *f = fopen(path, "wbx");
#endif
    assert(f);
    for (int i = 0; i < 8193; ++i) assert(fputc(i & 255, f) != EOF);
    assert(!fclose(f));
    cancel_pending(path);
#ifdef _WIN32
    DWORD before, after;
    assert(GetProcessHandleCount(GetCurrentProcess(), &before));
#else
    int before = open(path, O_RDONLY);
    assert(before >= 0);
    close(before);
#endif
    for (int i = 0; i < 32; ++i) {
        run(path, 8193, 0, 0);
        run(path, 8192, 0, FS_ERR_LIMIT);
        run(path, 9000, 1, 0);
        run("missing-r31.bin", 1, 0, FS_ERR_OPEN);
    }
#ifdef _WIN32
    assert(GetProcessHandleCount(GetCurrentProcess(), &after) && before == after);
#else
    int after = open(path, O_RDONLY);
    assert(after == before);
    close(after);
#ifdef FS_AIO_READ
    assert(issued == reaped);
#endif
#endif
    assert(!remove(path));
    puts("PASS multi-block reads, limit, cancellation, failed opens and handle reuse");
}
