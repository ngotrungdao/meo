/* A call borrows UTF-8 bytes, conversion scratch and result storage from
   one local buffer. Only the text reader transfers a handle to Meo. */
#ifndef MEO_STD_FILESYSTEM_H
#define MEO_STD_FILESYSTEM_H
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <stddef.h>
#include <limits.h>
#include <string.h>

enum { FS_ERR_PATH = 1, FS_ERR_OPEN, FS_ERR_TYPE, FS_ERR_OFFSET, FS_ERR_LENGTH,
       FS_ERR_RANGE, FS_ERR_SEEK, FS_ERR_READ, FS_ERR_WRITE,
       FS_ERR_TRUNCATE, FS_ERR_METADATA, FS_ERR_CLOSE, FS_ERR_PLATFORM,
       FS_ERR_LIMIT, FS_ERR_RENAME, FS_ERR_MKDIR, FS_ERR_REMOVE,
       FS_ERR_RMDIR, FS_ERR_LIST, FS_ERR_ENCODING, FS_ERR_BUSY };

typedef struct { char *bytes; size_t length; } FsPath;
typedef struct {
    int64_t count;
    int operation;
    unsigned long code, close_code;
    int close_failed, kind;
} FsResult;

#ifdef _WIN32
#include <windows.h>
static wchar_t *fs_wide_path(FsPath path, FsResult *result) {
    if (!path.length || path.length > INT_MAX || memchr(path.bytes, 0, path.length)) {
        result->operation = FS_ERR_PATH; result->code = ERROR_INVALID_NAME; return NULL;
    }
    int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.bytes, (int)path.length, NULL, 0);
    if (!wide_length) {
        result->operation = FS_ERR_PATH; result->code = GetLastError(); return NULL;
    }
    /* UTF-16 never needs more code units than the UTF-8 byte count. */
    wchar_t *wide = (wchar_t *)(path.bytes + path.length + (path.length & 1));
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.bytes, (int)path.length, wide, wide_length)) {
        result->operation = FS_ERR_PATH; result->code = GetLastError(); return NULL;
    }
    wide[wide_length] = 0;
    return wide;
}

static void fs_check_disk(HANDLE file, FsResult *result) {
    SetLastError(ERROR_SUCCESS);
    DWORD type = GetFileType(file);
    if (type != FILE_TYPE_DISK) {
        DWORD code = GetLastError();
        result->operation = FS_ERR_TYPE; result->code = code ? code : ERROR_NOT_SUPPORTED;
    } else {
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(file, &info)) {
            result->operation = FS_ERR_TYPE; result->code = GetLastError();
        } else if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            result->operation = FS_ERR_TYPE; result->code = ERROR_DIRECTORY;
        }
    }
}

static HANDLE fs_open_wide(const wchar_t *wide, DWORD access, DWORD creation, DWORD flags, FsResult *result) {
    HANDLE file = CreateFileW(wide, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, creation, FILE_FLAG_BACKUP_SEMANTICS | flags, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        result->operation = FS_ERR_OPEN; result->code = GetLastError(); return file;
    }
    fs_check_disk(file, result);
    return file;
}

static HANDLE fs_open(FsPath path, DWORD access, DWORD creation, FsResult *result) {
    wchar_t *wide = fs_wide_path(path, result);
    if (!wide) return INVALID_HANDLE_VALUE;
    return fs_open_wide(wide, access, creation, 0, result);
}
static void fs_close(HANDLE file, FsResult *result) {
    if (!CloseHandle(file)) {
        result->close_failed = 1; result->close_code = GetLastError();
        if (!result->operation) { result->operation = FS_ERR_CLOSE; result->code = result->close_code; }
    }
}

#elif defined(__linux__) || defined(__APPLE__)
#include <fcntl.h>
#include <signal.h>
extern int mkstemp(char *);
#include <sys/stat.h>
#include <unistd.h>
extern int ftruncate(int, off_t);
/* Reject malformed paths even when the adapter is exercised directly. */
static int fs_utf8(const unsigned char *bytes, size_t n) {
    for (size_t i = 0; i < n;) {
        unsigned c = bytes[i++];
        if (c < 128) continue;
        if (c < 0xc2 || c > 0xf4) return 0;
        size_t extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (extra > n - i) return 0;
        unsigned second = bytes[i];
        if ((c == 0xe0 && second < 0xa0) || (c == 0xed && second >= 0xa0) ||
            (c == 0xf0 && second < 0x90) || (c == 0xf4 && second >= 0x90)) return 0;
        while (extra--) if ((bytes[i++] & 0xc0) != 0x80) return 0;
    }
    return 1;
}

static const char *fs_posix_file_path(FsPath path, FsResult *result) {
    if (!path.length || memchr(path.bytes, 0, path.length)) {
        result->operation = FS_ERR_PATH; result->code = EINVAL; return NULL;
    }
    if (!fs_utf8((const unsigned char *)path.bytes, path.length)) {
        result->operation = FS_ERR_PATH; result->code = EILSEQ; return NULL;
    }
    path.bytes[path.length] = 0;
    return path.bytes;
}
static int fs_posix_open_path(const char *name, int flags, FsResult *result) {
    int file = open(name, flags | O_NONBLOCK, 0666);
    int error = errno;
    if (file < 0) {
        result->operation = error == EISDIR ? FS_ERR_TYPE : FS_ERR_OPEN; result->code = error; return -1;
    }
    struct stat info;
    if (fcntl(file, F_SETFD, FD_CLOEXEC) < 0) {
        result->operation = FS_ERR_OPEN; result->code = errno;
    } else if (fstat(file, &info)) {
        result->operation = FS_ERR_TYPE; result->code = errno;
    } else if (!S_ISREG(info.st_mode)) {
        result->operation = FS_ERR_TYPE; result->code = S_ISDIR(info.st_mode) ? EISDIR : EINVAL;
    }
    return file;
}
static void fs_posix_file_close(int file, FsResult *result) {
    if (close(file)) {
        int error = errno;
        result->close_failed = 1; result->close_code = error;
        if (!result->operation) { result->operation = FS_ERR_CLOSE; result->code = error; }
    }
}
static int fs_posix_file_open(FsPath path, int flags, FsResult *result) {
    const char *name = fs_posix_file_path(path, result);
    if (!name) return -1;
    return fs_posix_open_path(name, flags, result);
}
#endif

// meo:auto
static FsResult fs_transfer(FsPath path, unsigned char *output, const unsigned char *input,
                            size_t capacity, int64_t length, int64_t offset, int writing) {
    FsResult result = {0};
#ifdef _WIN32
    if (offset < 0) {
        result.operation = FS_ERR_OFFSET; result.code = ERROR_INVALID_PARAMETER; return result;
    }
    if (writing && (length < 0 || (uint64_t)length > capacity)) {
        result.operation = FS_ERR_LENGTH; result.code = ERROR_INVALID_PARAMETER; return result;
    }
    if (writing && length > INT64_MAX - offset) {
        result.operation = FS_ERR_RANGE; result.code = ERROR_ARITHMETIC_OVERFLOW; return result;
    }
    HANDLE file = fs_open(path, writing ? GENERIC_WRITE : GENERIC_READ, OPEN_EXISTING, &result);
    if (file == INVALID_HANDLE_VALUE) return result;
    if (!result.operation) {
        LARGE_INTEGER position; position.QuadPart = offset;
        if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN)) {
            result.operation = FS_ERR_SEEK; result.code = GetLastError();
        } else {
            size_t used = 0, total = writing ? (size_t)length : capacity;
            while (used < total) {
                size_t remaining = total - used;
                DWORD request = remaining > 0x7ffff000u ? 0x7ffff000u : (DWORD)remaining;
                DWORD got = 0;
                int ok = writing ? WriteFile(file, input + used, request, &got, NULL) :
                                   ReadFile(file, output + used, request, &got, NULL);
                if (!ok) {
                    result.operation = writing ? FS_ERR_WRITE : FS_ERR_READ; result.code = GetLastError(); break;
                }
                used += got;
                if (got < request) break;
            }
            result.count = (int64_t)used;
        }
    }
    fs_close(file, &result);
#elif defined(__linux__) || defined(__APPLE__)
    if (offset < 0) { result.operation = FS_ERR_OFFSET; result.code = EINVAL; return result; }
    if (writing && (length < 0 || (uint64_t)length > capacity)) {
        result.operation = FS_ERR_LENGTH; result.code = EINVAL; return result;
    }
    if (writing && length > INT64_MAX - offset) {
        result.operation = FS_ERR_RANGE; result.code = EOVERFLOW; return result;
    }
    int file = fs_posix_file_open(path, writing ? O_WRONLY : O_RDONLY, &result);
    if (file < 0) return result;
    if (!result.operation) {
        off_t position = (off_t)offset;
        if ((int64_t)position != offset) { result.operation = FS_ERR_SEEK; result.code = EOVERFLOW; }
        else if (lseek(file, position, SEEK_SET) == (off_t)-1) {
            result.operation = FS_ERR_SEEK; result.code = errno;
        } else {
            size_t used = 0, total = writing ? (size_t)length : capacity;
            while (used < total) {
                size_t left = total - used, request = left > 0x7ffff000u ? 0x7ffff000u : left;
                ssize_t count = writing ? write(file, input + used, request) :
                                          read(file, output + used, request);
                if (count < 0 && errno == EINTR) continue;
                if (count < 0) { result.operation = writing ? FS_ERR_WRITE : FS_ERR_READ; result.code = errno; break; }
                used += (size_t)count;
                if ((size_t)count < request) break;
            }
            result.count = (int64_t)used;
        }
    }
    fs_posix_file_close(file, &result);
#else
    (void)path; (void)input; (void)output; (void)capacity; (void)length; (void)offset; (void)writing;
    result.operation = FS_ERR_PLATFORM; result.code = 50;
#endif
    return result;
}

// meo:end
// meo:auto
static FsResult fs_create(FsPath path) {
    FsResult result = {0};
#ifdef _WIN32
    HANDLE file = fs_open(path, GENERIC_WRITE, CREATE_NEW, &result);
    if (file != INVALID_HANDLE_VALUE) fs_close(file, &result);
#elif defined(__linux__) || defined(__APPLE__)
    int file = fs_posix_file_open(path, O_WRONLY | O_CREAT | O_EXCL, &result);
    if (file >= 0) fs_posix_file_close(file, &result);
#else
    (void)path; result.operation = FS_ERR_PLATFORM; result.code = 50;
#endif
    return result;
}

// meo:end
// meo:auto
static FsResult fs_truncate(FsPath path, int64_t length) {
    FsResult result = {0};
#ifdef _WIN32
    if (length < 0) {
        result.operation = FS_ERR_LENGTH; result.code = ERROR_INVALID_PARAMETER; return result;
    }
    HANDLE file = fs_open(path, GENERIC_WRITE, OPEN_EXISTING, &result);
    if (file == INVALID_HANDLE_VALUE) return result;
    if (!result.operation) {
        LARGE_INTEGER position; position.QuadPart = length;
        if (!SetFilePointerEx(file, position, NULL, FILE_BEGIN)) {
            result.operation = FS_ERR_SEEK; result.code = GetLastError();
        } else if (!SetEndOfFile(file)) {
            result.operation = FS_ERR_TRUNCATE; result.code = GetLastError();
        }
    }
    fs_close(file, &result);
#elif defined(__linux__) || defined(__APPLE__)
    if (length < 0) { result.operation = FS_ERR_LENGTH; result.code = EINVAL; return result; }
    int file = fs_posix_file_open(path, O_WRONLY, &result);
    if (file < 0) return result;
    if (!result.operation) {
        off_t size = (off_t)length;
        if ((int64_t)size != length) { result.operation = FS_ERR_TRUNCATE; result.code = EOVERFLOW; }
        else if (ftruncate(file, size)) { result.operation = FS_ERR_TRUNCATE; result.code = errno; }
    }
    fs_posix_file_close(file, &result);
#else
    (void)path; (void)length; result.operation = FS_ERR_PLATFORM; result.code = 50;
#endif
    return result;
}

// meo:end
// meo:auto
static FsResult fs_info(FsPath path) {
    FsResult result = {0};
#ifdef _WIN32
    wchar_t *wide = fs_wide_path(path, &result);
    if (!wide) return result;
    HANDLE file = CreateFileW(wide, FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD code = GetLastError();
        if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND) {
            result.operation = FS_ERR_OPEN; result.code = code;
        }
        return result;
    }

    SetLastError(ERROR_SUCCESS);
    DWORD type = GetFileType(file), code = GetLastError();
    if (type == FILE_TYPE_UNKNOWN && code) {
        result.operation = FS_ERR_TYPE; result.code = code;
    } else if (type != FILE_TYPE_DISK) {
        result.kind = 3;
    } else {
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(file, &info)) {
            result.operation = FS_ERR_METADATA; result.code = GetLastError();
        } else if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            result.kind = 2;
        } else {
            uint64_t size = ((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
            if (size > INT64_MAX) {
                result.operation = FS_ERR_METADATA; result.code = ERROR_ARITHMETIC_OVERFLOW;
            } else {
                result.kind = 1; result.count = (int64_t)size;
            }
        }
    }
    fs_close(file, &result);
#elif defined(__linux__) || defined(__APPLE__)
    const char *name = fs_posix_file_path(path, &result);
    if (!name) return result;
    struct stat info;
    int status = stat(name, &info), error = errno;
    if (status) {
        if (error != ENOENT && error != ENOTDIR) { result.operation = FS_ERR_OPEN; result.code = error; }
    } else if (S_ISDIR(info.st_mode)) {
        result.kind = 2;
    } else if (!S_ISREG(info.st_mode)) {
        result.kind = 3;
    } else if (info.st_size < 0 || (uintmax_t)info.st_size > INT64_MAX) {
        result.operation = FS_ERR_METADATA; result.code = EOVERFLOW;
    } else {
        result.kind = 1; result.count = (int64_t)info.st_size;
    }
#else
    (void)path; result.operation = FS_ERR_PLATFORM; result.code = 50;
#endif
    return result;
}
// meo:end


/* Replace the path after the last OS call. The first 32 bytes hold four
   unaligned int64 fields. A zero operation means success. */
static int64_t fs_finish(void *scratch, FsResult result) {
    int64_t fields[] = {result.code, result.close_code, result.kind, result.close_failed};
    memcpy(scratch, fields, sizeof fields);
    return result.operation ? -result.operation : result.count;
}

static int64_t meoFsField(const void *scratch, int64_t index) {
    int64_t value;
    if (index < 0 || index >= 4) return -1;
    memcpy(&value, (const char *)scratch + sizeof value * index, sizeof value);
    return value;
}

// meo:auto
static int64_t meoFsRead(void *scratch, int64_t n, void *out, int64_t capacity, int64_t offset) {
    return fs_finish(scratch, fs_transfer((FsPath){scratch, n}, out, NULL, capacity, 0, offset, 0));
}

// meo:end
// meo:auto
static int64_t meoFsWrite(void *scratch, int64_t n, const void *in, int64_t capacity,
                          int64_t length, int64_t offset) {
    return fs_finish(scratch, fs_transfer((FsPath){scratch, n}, NULL, in, capacity, length, offset, 1));
}

// meo:end
// meo:auto
static int64_t meoFsCreate(void *scratch, int64_t n) {
    return fs_finish(scratch, fs_create((FsPath){scratch, n}));
}

// meo:end
// meo:auto
static int64_t meoFsTruncate(void *scratch, int64_t n, int64_t length) {
    return fs_finish(scratch, fs_truncate((FsPath){scratch, n}, length));
}

// meo:end
// meo:auto
static int64_t meoFsInfo(void *scratch, int64_t n) {
    return fs_finish(scratch, fs_info((FsPath){scratch, n}));
}

// meo:end
// meo:auto
/* One worker owns one file, with at most one read in flight. No native
   request may outlive its stack buffer, including after delivery expires. */
typedef int (*FsAppend)(void *, const void *, size_t);
#if defined(MEO_ASYNC_STREAM) && !defined(MEO_FS_BLOCKING_READS)
#if defined(_WIN32)
#define FS_OVERLAPPED_READ 1
#elif defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__)
#include <aio.h>
#include <time.h>
#define FS_AIO_READ 1
#elif defined(__linux__) && defined(__has_include)
#if __has_include(<linux/io_uring.h>) && __has_include(<linux/version.h>)
#include <linux/version.h>
#include <sys/syscall.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 6, 0) && defined(SYS_io_uring_setup) && defined(SYS_io_uring_enter) && defined(SYS_io_uring_register)
#include <linux/io_uring.h>
#include <sys/mman.h>
#include <poll.h>
extern long syscall(long, ...);
#define FS_RING_READ 1
#endif
#endif
#endif
#endif

#ifdef FS_RING_READ
/* A private two-entry ring needs no shared dispatcher or retained user
   pointers. A read and its cancellation have distinct completion tags. */
typedef struct {
    int fd;
    struct io_uring_params params;
    unsigned char *map;
    struct io_uring_sqe *entries;
    size_t map_size, entries_size;
} FsRing;

static void fs_ring_close(FsRing *r) {
    if (r->entries && r->entries != MAP_FAILED) munmap(r->entries, r->entries_size);
    if (r->map && r->map != MAP_FAILED) munmap(r->map, r->map_size);
    if (r->fd >= 0) close(r->fd);
    r->fd = -1;
}

static int fs_ring_open(FsRing *r) {
    struct io_uring_params *p = &r->params;
    r->fd = (int)syscall(SYS_io_uring_setup, 2u, p);
    if (r->fd < 0) return 0;
    if (!(p->features & IORING_FEAT_SINGLE_MMAP)) goto unavailable;
    enum { count = IORING_OP_READ + 1 };
    union {
        struct io_uring_probe probe;
        unsigned char bytes[sizeof(struct io_uring_probe) + count * sizeof(struct io_uring_probe_op)];
    } caps;
    memset(&caps, 0, sizeof caps);
    if (syscall(SYS_io_uring_register, r->fd, IORING_REGISTER_PROBE, &caps, count) ||
        caps.probe.ops_len < count ||
        !(caps.probe.ops[IORING_OP_READ].flags & IO_URING_OP_SUPPORTED) ||
        !(caps.probe.ops[IORING_OP_ASYNC_CANCEL].flags & IO_URING_OP_SUPPORTED)) goto unavailable;
    r->map_size = p->cq_off.cqes + p->cq_entries * sizeof(struct io_uring_cqe);
    size_t sq_size = p->sq_off.array + p->sq_entries * sizeof(unsigned);
    if (sq_size > r->map_size) r->map_size = sq_size;
    r->entries_size = p->sq_entries * sizeof(*r->entries);
    r->map = mmap(NULL, r->map_size, PROT_READ | PROT_WRITE, MAP_SHARED, r->fd, IORING_OFF_SQ_RING);
    if (r->map == MAP_FAILED) goto unavailable;
    r->entries = mmap(NULL, r->entries_size, PROT_READ | PROT_WRITE, MAP_SHARED, r->fd, IORING_OFF_SQES);
    if (r->entries != MAP_FAILED) return 1;
unavailable:
    fs_ring_close(r);
    return 0;
}

static int fs_ring_submit(FsRing *r, struct io_uring_sqe entry) {
    struct io_sqring_offsets *sq = &r->params.sq_off;
    unsigned *tail = (unsigned *)(r->map + sq->tail);
    unsigned pos = *tail, slot = pos & (r->params.sq_entries - 1);
    r->entries[slot] = entry;
    ((unsigned *)(r->map + sq->array))[slot] = slot;
    __atomic_store_n(tail, pos + 1, __ATOMIC_RELEASE);
    /* No SQPOLL. Only this worker can cause consumption of an entry. */
    for (;;) {
        long rc = syscall(SYS_io_uring_enter, r->fd, 1u, 0u, 0u, NULL, 0u);
        if (rc == 1 || __atomic_load_n((unsigned *)(r->map + sq->head), __ATOMIC_ACQUIRE) == pos + 1)
            return 1;
        if (rc < 0 && errno == EINTR) continue;
        __atomic_store_n(tail, pos, __ATOMIC_RELEASE);
        return 0;
    }
}
#endif

typedef struct {
    FsAppend append;
    void *sink;
    uint64_t offset;
    int enabled;
#ifdef FS_OVERLAPPED_READ
    HANDLE event;
#elif defined(FS_RING_READ)
    FsRing ring;
#endif
} FsReader;

static void fs_reader_init(FsReader *r) {
#ifdef FS_OVERLAPPED_READ
    r->event = CreateEventW(NULL, TRUE, FALSE, NULL);
    r->enabled = r->event != NULL;
#elif defined(FS_RING_READ)
    r->enabled = fs_ring_open(&r->ring);
#elif defined(FS_AIO_READ)
    r->enabled = 1;
#else
    (void)r;
#endif
}

static void fs_reader_close(FsReader *r) {
#ifdef FS_OVERLAPPED_READ
    if (r->event) CloseHandle(r->event);
#elif defined(FS_RING_READ)
    if (r->enabled) fs_ring_close(&r->ring);
#else
    (void)r;
#endif
}

static int fs_reader_active(FsReader *r) {
    return r->append(r->sink, NULL, 0);
}

#if defined(__linux__) || defined(__APPLE__)
static int fs_read_blocking(FsReader *r, int fd, char *dest, size_t size, unsigned long *error) {
    ssize_t got;
    do { got = read(fd, dest, size); }
    while (got < 0 && errno == EINTR && (!r || fs_reader_active(r)));
    if (got < 0) *error = errno;
    return (int)got;
}
#endif

/* Return a byte count or -1 with a native error. The owner may discard
   a successful result if cancellation won the delivery race. */
static int fs_read_some(FsReader *r, void *file, char *dest, size_t size, unsigned long *error) {
#ifdef _WIN32
    DWORD got = 0;
#ifdef FS_OVERLAPPED_READ
    if (r && r->enabled) {
        OVERLAPPED io = {0};
        io.Offset = (DWORD)r->offset;
        io.OffsetHigh = (DWORD)(r->offset >> 32);
        io.hEvent = r->event;
        if (!ReadFile(file, dest, (DWORD)size, &got, &io)) {
            DWORD code = GetLastError();
            if (code == ERROR_HANDLE_EOF) return 0;
            if (code != ERROR_IO_PENDING) { *error = code; return -1; }
            while (WaitForSingleObject(io.hEvent, 5) == WAIT_TIMEOUT) {
                if (fs_reader_active(r)) continue;
                CancelIoEx(file, &io);
                break;
            }
            if (!GetOverlappedResult(file, &io, &got, TRUE)) {
                *error = GetLastError();
                return *error == ERROR_HANDLE_EOF ? 0 : -1;
            }
        }
        return (int)got;
    }
#endif
    if (ReadFile(file, dest, (DWORD)size, &got, NULL)) return (int)got;
    *error = GetLastError();
    return -1;
#elif defined(__linux__) || defined(__APPLE__)
    int fd = (int)((uintptr_t)file - 1);
#ifdef FS_AIO_READ
    if (r && r->enabled) {
        struct aiocb cb = {0};
        cb.aio_fildes = fd;
        cb.aio_offset = (off_t)r->offset;
        cb.aio_buf = dest;
        cb.aio_nbytes = size;
        cb.aio_sigevent.sigev_notify = SIGEV_NONE;
        if (!aio_read(&cb)) {
            const struct aiocb *list[] = {&cb};
            struct timespec interval = {0, 5000000};
            int status, cancelled = 0;
            while ((status = aio_error(&cb)) == EINPROGRESS) {
                if (!cancelled && !fs_reader_active(r)) {
                    aio_cancel(fd, &cb);
                    cancelled = 1;
                }
                aio_suspend(list, 1, &interval);
            }
            ssize_t got = aio_return(&cb);
            if (status || got < 0) { *error = status > 0 ? status : errno; return -1; }
            return (int)got;
        }
        if (r->offset || (errno != EAGAIN && errno != ENOSYS && errno != ENOTSUP && errno != EINVAL)) {
            *error = errno;
            return -1;
        }
        r->enabled = 0;
    }
#elif defined(FS_RING_READ)
    if (r && r->enabled) {
        FsRing *ring = &r->ring;
        struct io_uring_sqe request = {.opcode = IORING_OP_READ, .flags = IOSQE_ASYNC,
            .fd = fd, .off = r->offset, .addr = (uintptr_t)dest, .len = (unsigned)size, .user_data = 1};
        if (!fs_ring_submit(ring, request)) {
            /* The SQ head never advanced. Only the first read can switch
               to the sequential descriptor without losing its position. */
            if (r->offset) { *error = errno ? errno : EIO; return -1; }
            fs_ring_close(ring);
            r->enabled = 0;
            return fs_read_blocking(r, fd, dest, size, error);
        }
        struct io_cqring_offsets *cq = &ring->params.cq_off;
        unsigned *head = (unsigned *)(ring->map + cq->head);
        unsigned *tail = (unsigned *)(ring->map + cq->tail);
        struct io_uring_cqe *entries = (void *)(ring->map + cq->cqes);
        struct pollfd wait = {ring->fd, POLLIN, 0};
        int pending = 1, cancelled = 0, result = -EIO;
        while (pending) {
            unsigned pos = *head;
            if (pos != __atomic_load_n(tail, __ATOMIC_ACQUIRE)) {
                struct io_uring_cqe event = entries[pos & (ring->params.cq_entries - 1)];
                if (event.user_data == 1) result = event.res;
                __atomic_store_n(head, pos + 1, __ATOMIC_RELEASE);
                --pending;
                continue;
            }
            if (!cancelled && !fs_reader_active(r)) {
                struct io_uring_sqe cancel = {.opcode = IORING_OP_ASYNC_CANCEL,
                    .fd = -1, .addr = 1, .user_data = 2};
                pending += fs_ring_submit(ring, cancel);
                cancelled = 1;
            }
            poll(&wait, 1, 5);
        }
        if (result < 0) { *error = (unsigned long)-result; return -1; }
        return result;
    }
#endif
    return fs_read_blocking(r, fd, dest, size, error);
#else
    *error = 50;
    return -1;
#endif
}

/* Ownership crosses the call only through the reader's NativeResource.
   Encode fd + 1 so a valid descriptor zero is distinct from null. */
static void *fs_open_text(void *scratch, int64_t n, int64_t limit, FsReader *reader) {
    FsResult result = {0};
    FsPath path = {scratch, n};
#ifdef _WIN32
    if (limit < 0) { result.operation = FS_ERR_LENGTH; result.code = ERROR_INVALID_PARAMETER; }
    else {
        wchar_t *wide = fs_wide_path(path, &result);
        DWORD flags = reader && reader->enabled ? FILE_FLAG_OVERLAPPED : 0;
        HANDLE file = wide ? fs_open_wide(wide, GENERIC_READ, OPEN_EXISTING, flags, &result) : INVALID_HANDLE_VALUE;
        if (wide && flags && file == INVALID_HANDLE_VALUE &&
            (result.code == ERROR_INVALID_PARAMETER || result.code == ERROR_NOT_SUPPORTED)) {
            reader->enabled = 0;
            result = (FsResult){0};
            file = fs_open_wide(wide, GENERIC_READ, OPEN_EXISTING, 0, &result);
        }
        if (!result.operation) return file;
        if (file != INVALID_HANDLE_VALUE) fs_close(file, &result);
    }
#elif defined(__linux__) || defined(__APPLE__)
    if (limit < 0) { result.operation = FS_ERR_LENGTH; result.code = EINVAL; }
    else {
        int file = fs_posix_file_open(path, O_RDONLY, &result);
        if (!result.operation) return (void *)((uintptr_t)file + 1);
        if (file >= 0) fs_posix_file_close(file, &result);
    }
#else
    result.operation = FS_ERR_PLATFORM; result.code = 50;
#endif
    /* An open failure has no handle. Return the operation in the kind slot. */
    result.kind = -result.operation;
    fs_finish(scratch, result);
    return NULL;
}

static uint8_t *meoFsOpenText(void *scratch, int64_t n, int64_t limit) {
    return fs_open_text(scratch, n, limit, NULL);
}

static int meoFsCloseText(uint8_t *file) {
#ifdef _WIN32
    return CloseHandle(file) ? 0 : (int)GetLastError();
#elif defined(__linux__) || defined(__APPLE__)
    return close((int)((uintptr_t)file - 1)) ? errno : 0;
#else
    return 50;
#endif
}

// meo:end
// meo:auto
static int64_t meoFsEncodingCode(void) {
#ifdef _WIN32
    return ERROR_NO_UNICODE_TRANSLATION;
#else
    return EILSEQ;
#endif
}

// meo:end
// meo:auto
/* Short reads are not EOF. Probe one byte beyond the limit without
   publishing that byte or growing the caller's buffer. */
static int64_t fs_fill(FsReader *reader, void *file, void *scratch, void *out, int64_t used, int64_t end, int64_t limit) {
    FsResult result = {0};
    while (used < end || used == limit) {
        char probe;
        char *dest = used == limit ? &probe : (char *)out + used;
        size_t request = used == limit ? 1 : end - used > 4096 ? 4096 : (size_t)(end - used);
        if (reader && !fs_reader_active(reader)) break;
        int got = fs_read_some(reader, file, dest, request, &result.code);
        if (got < 0) { result.operation = FS_ERR_READ; break; }
#ifdef _WIN32
        const unsigned long overflow = ERROR_INSUFFICIENT_BUFFER;
#else
        const unsigned long overflow = EFBIG;
#endif
        if (!got) break;
        if (used == limit) { result.operation = FS_ERR_LIMIT; result.code = overflow; break; }
        used += got;
        if (reader) reader->offset += (unsigned)got;
    }
    return result.operation ? fs_finish(scratch, result) : used;
}

static int64_t meoFsFill(void *file, void *scratch, void *out, int64_t used, int64_t end, int64_t limit) {
    return fs_fill(NULL, file, scratch, out, used, end, limit);
}

// meo:end
// meo:auto
/* Return one sequential read. Short reads are data, only zero means EOF.
   A synchronous call borrows both the file and the output storage. */
static int64_t meoFsReadChunk(void *file, void *out, int64_t capacity) {
    unsigned long error = 0;
    size_t request = capacity > 1048576 ? 1048576 : (size_t)capacity;
    int got = fs_read_some(NULL, file, out, request, &error);
    return got < 0 ? -(int64_t)(error ? error : EIO) : got;
}
// meo:end
// meo:auto
#ifdef _WIN32
typedef HANDLE FsFile;
#else
typedef int FsFile;
#endif
static void fs_write_all(FsFile file, const char *bytes, size_t size, FsResult *result) {
    size_t used = 0;
    while (!result->operation && used < size) {
        size_t left = size - used, request = left > 0x7ffff000u ? 0x7ffff000u : left;
#ifdef _WIN32
        DWORD count = 0;
        if (!WriteFile(file, bytes + used, (DWORD)request, &count, NULL)) {
            result->operation = FS_ERR_WRITE; result->code = GetLastError(); break;
        }
        if (!count) { result->operation = FS_ERR_WRITE; result->code = ERROR_WRITE_FAULT; break; }
#else
        ssize_t count = write(file, bytes + used, request);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { result->operation = FS_ERR_WRITE; result->code = count < 0 ? errno : EIO; break; }
#endif
        used += (size_t)count;
    }
}

// meo:end
// meo:auto
static int64_t meoFsWriteText(void *scratch, int64_t n, const void *bytes, int64_t size) {
    FsResult result = {0};
    FsPath path = {scratch, n};
#ifdef _WIN32
    HANDLE file = fs_open(path, GENERIC_WRITE, CREATE_ALWAYS, &result);
    if (file != INVALID_HANDLE_VALUE) {
        fs_write_all(file, bytes, size, &result);
        fs_close(file, &result);
    }
#else
    int file = fs_posix_file_open(path, O_WRONLY | O_CREAT, &result);
    if (file >= 0) {
        if (!result.operation && ftruncate(file, 0)) { result.operation = FS_ERR_WRITE; result.code = errno; }
        fs_write_all(file, bytes, size, &result);
        fs_posix_file_close(file, &result);
    }
#endif
    return fs_finish(scratch, result);
}

// One worker-owned copy contains path scratch, payload and a length trailer.
// Return only the four result words, including the first error and close status.
static int64_t meoFsWriteWorker(uint8_t *state, int64_t size) {
    if (!state || size < 40) return -6;
    int64_t n;
    memcpy(&n, state + size - 8, sizeof n);
    if (n < 0 || n > (size - 40) / 3) return -6;
    int64_t start = 3 * n + 32;
    int64_t status = meoFsWriteText(state, n, state + start, size - start - 8);
    memcpy(state + 16, &status, sizeof status);
    return 32;
}

// meo:end
// meo:auto
#ifdef _WIN32
/* The bundled Windows headers omit these handle-information declarations. */
enum { MEO_FILE_RENAME_INFO = 3, MEO_FILE_DISPOSITION_INFO = 4 };
typedef int (WINAPI *FsSetInfo)(HANDLE, int, void *, DWORD);
typedef struct FsRename {
    unsigned char replace;
    HANDLE root;
    DWORD name_bytes;
    wchar_t name[];
} FsRename;

#else
static const char fs_pattern[] = ".meosave-XXXXXX";
#endif

/* Cleanup cannot allocate or let a broken diagnostic pipe interrupt close. */
static void fs_diagnostic(const char *message, size_t length) {
#ifdef _WIN32
    DWORD written; HANDLE error = GetStdHandle(STD_ERROR_HANDLE);
    if (error && error != INVALID_HANDLE_VALUE) (void)WriteFile(error, message, (DWORD)length, &written, NULL);
#else
    sigset_t set, old, pending; int had_pending;
    if (sigemptyset(&set) || sigaddset(&set, SIGPIPE) || sigprocmask(SIG_BLOCK, &set, &old)) return;
    if (sigpending(&pending)) { (void)sigprocmask(SIG_SETMASK, &old, NULL); return; }
    had_pending = sigismember(&pending, SIGPIPE);
    if (had_pending < 0) { (void)sigprocmask(SIG_SETMASK, &old, NULL); return; }
    size_t offset = 0;
    while (offset < length) {
        ssize_t n = write(2, message + offset, length - offset);
        if (n > 0) { offset += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EPIPE && !had_pending && !sigpending(&pending) && sigismember(&pending, SIGPIPE) == 1) {
            int signal_number; (void)sigwait(&set, &signal_number);
        }
        break;
    }
    (void)sigprocmask(SIG_SETMASK, &old, NULL);
#endif
}

static void fs_save_failure(unsigned long code, const char *name, FsPath path) {
    char digits[sizeof(code) * 3];
    size_t i = sizeof digits;
    do { digits[--i] = (char)('0' + code % 10); code /= 10; } while (code);
    static const char message[] = "MEO save cleanup failed: ";
    static const char suffix[] = "; temporary file ";
    fs_diagnostic(message, sizeof message - 1);
    fs_diagnostic(digits + i, sizeof digits - i);
    fs_diagnostic(suffix, sizeof suffix - 1);
    fs_diagnostic(name, strlen(name));
    if (path.length) {
        static const char location[] = " in directory of ";
        fs_diagnostic(location, sizeof location - 1);
        fs_diagnostic(path.bytes, path.length);
    }
    fs_diagnostic("\n", 1);
}

/* Preflight scratch before acquiring a temporary file. On Windows reserve
   separate regions for the rename record and the sibling temporary path. */
static int64_t meoFsSaveSpace(void *scratch, int64_t n) {
    FsResult result = {0};
    FsPath path = {scratch, n};
#ifdef _WIN32
    wchar_t *input = fs_wide_path(path, &result);
    if (input) {
        DWORD needed = GetFullPathNameW(input, 0, NULL, NULL);
        if (needed) return (int64_t)needed * 4 + 128 + offsetof(FsRename, name);
        result.operation = FS_ERR_PATH; result.code = GetLastError();
    }
#else
    const char *target = fs_posix_file_path(path, &result);
    if (target) {
        if (target[n - 1] != '/') return n + sizeof fs_pattern;
        result.operation = FS_ERR_PATH; result.code = EINVAL;
    }
#endif
    return fs_finish(scratch, result);
}

static int64_t fs_publish(void *scratch, int64_t n, const void *bytes, int64_t size,
                             void *work, int64_t space, int replace) {
    FsResult result = {0};
#ifdef _WIN32
    FsPath path = {scratch, n};
    wchar_t *input = fs_wide_path(path, &result);
    if (!input) return fs_finish(scratch, result);
    FsRename *record = work;
    size_t header = offsetof(FsRename, name);
    if (space < (int64_t)header + 132) return -FS_ERR_PATH;
    DWORD needed = (DWORD)((space - header - 128) / 4);
    wchar_t *part = NULL;
    DWORD length = GetFullPathNameW(input, needed, record->name, &part);
    if (!length || length >= needed || !part || !*part) {
        result.operation = FS_ERR_PATH;
        result.code = !length ? GetLastError() : length >= needed ? ERROR_INSUFFICIENT_BUFFER : ERROR_INVALID_NAME;
        return fs_finish(scratch, result);
    }
    if (length > (UINT32_MAX - header) / sizeof(wchar_t) - 1) {
        result.operation = FS_ERR_PATH; result.code = ERROR_FILENAME_EXCED_RANGE;
        return fs_finish(scratch, result);
    }
    memset(record, 0, header);
    record->replace = replace;
    record->name_bytes = length * sizeof(wchar_t);
    size_t rename_size = header + record->name_bytes + sizeof(wchar_t);
    size_t directory = (size_t)(part - record->name);
    wchar_t *temporary = record->name + needed;
    memcpy(temporary, record->name, directory * sizeof(wchar_t));
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    FsSetInfo set_info = kernel ? (FsSetInfo)GetProcAddress(kernel, "SetFileInformationByHandle") : NULL;
    if (!set_info) {
        result.operation = FS_ERR_PLATFORM; result.code = ERROR_CALL_NOT_IMPLEMENTED;
        return fs_finish(scratch, result);
    }
    char name[64];
    HANDLE file = INVALID_HANDLE_VALUE;
    DWORD process = GetCurrentProcessId(), tick = GetTickCount();
    for (unsigned attempt = 0; attempt < 256; ++attempt) {
        snprintf(name, sizeof(name), ".meosave-%08lx-%08lx-%08x.tmp",
                 (unsigned long)process, (unsigned long)tick, attempt);
        size_t i = 0;
        do { temporary[directory + i] = (unsigned char)name[i]; } while (name[i++]);
        file = CreateFileW(temporary, GENERIC_WRITE | DELETE, 0, NULL,
                                 CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file != INVALID_HANDLE_VALUE) break;
        DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
            result.operation = FS_ERR_OPEN; result.code = code; return fs_finish(scratch, result);
        }
    }
    if (file == INVALID_HANDLE_VALUE) {
        result.operation = FS_ERR_OPEN; result.code = ERROR_FILE_EXISTS; return fs_finish(scratch, result);
    }
    fs_check_disk(file, &result);
    fs_write_all(file, bytes, size, &result);
    if (!result.operation && !set_info(file, MEO_FILE_RENAME_INFO, record, (DWORD)rename_size)) {
        result.operation = FS_ERR_RENAME; result.code = GetLastError();
    }
    if (result.operation) {
        unsigned char remove = 1;
        if (!set_info(file, MEO_FILE_DISPOSITION_INFO, &remove, sizeof remove)) {
            fs_save_failure(GetLastError(), name, path);
        }
    }
    fs_close(file, &result);
#else
    if (n <= 0 || space < n || (uint64_t)(space - n) < sizeof fs_pattern) return -FS_ERR_PATH;
    const char *target = scratch;
    const char *separator = strrchr(target, '/');
    size_t prefix = separator ? (size_t)(separator - target) + 1 : 0;
    char *temporary = work;
    memcpy(temporary, target, prefix);
    memcpy(temporary + prefix, fs_pattern, sizeof fs_pattern);
    int file = mkstemp(temporary);
    if (file < 0) {
        result.operation = FS_ERR_OPEN; result.code = errno;
        return fs_finish(scratch, result);
    }
    struct stat info;
    if (fcntl(file, F_SETFD, FD_CLOEXEC) < 0) {
        result.operation = FS_ERR_OPEN; result.code = errno;
    } else if (fstat(file, &info)) {
        result.operation = FS_ERR_TYPE; result.code = errno;
    } else if (!S_ISREG(info.st_mode)) {
        result.operation = FS_ERR_TYPE; result.code = EINVAL;
    }
    fs_write_all(file, bytes, size, &result);
    if (!result.operation && (replace ? rename(temporary, target) : link(temporary, target))) {
        result.operation = FS_ERR_RENAME; result.code = errno;
    }
    if ((result.operation || !replace) && unlink(temporary)) {
        fs_save_failure(errno, temporary, (FsPath){0});
    }
    fs_posix_file_close(file, &result);
#endif
    return fs_finish(scratch, result);
}

static int64_t meoFsSaveText(void *scratch, int64_t n, const void *bytes, int64_t size,
                             void *work, int64_t space) {
    return fs_publish(scratch, n, bytes, size, work, space, 1);
}

static int64_t meoFsPublishNew(void *scratch, int64_t n, const void *bytes, int64_t size,
                             void *work, int64_t space) {
    return fs_publish(scratch, n, bytes, size, work, space, 0);
}

// meo:end
#ifndef _WIN32
#include <dirent.h>
#ifdef __linux__
#include <sys/syscall.h>
extern long syscall(long, ...);
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1
#endif
#endif
#endif

// meo:auto
static int64_t meoFsPath(void *state, int64_t n, int64_t action) {
    FsResult result = {0};
    FsPath path = {state, n};
    int operation = action == 0 ? FS_ERR_MKDIR : action == 1 ? FS_ERR_REMOVE : FS_ERR_RMDIR;
#ifdef _WIN32
    wchar_t *name = fs_wide_path(path, &result);
    if (name && !(action == 0 ? CreateDirectoryW(name, NULL) :
                  action == 1 ? DeleteFileW(name) : RemoveDirectoryW(name))) {
        result.operation = operation; result.code = GetLastError();
    }
#else
    const char *name = fs_posix_file_path(path, &result);
    if (name && (action == 0 ? mkdir(name, 0777) : action == 1 ? unlink(name) : rmdir(name))) {
        result.operation = operation; result.code = errno;
    }
#endif
    return fs_finish(state, result);
}

// meo:end
// meo:auto
static int64_t meoFsRename(void *state, int64_t n, void *target, int64_t m) {
    FsResult result = {0};
#ifdef _WIN32
    wchar_t *from = fs_wide_path((FsPath){state, n}, &result);
    wchar_t *to = from ? fs_wide_path((FsPath){target, m}, &result) : NULL;
    if (to && !MoveFileExW(from, to, 0)) { result.operation = FS_ERR_RENAME; result.code = GetLastError(); }
#else
    const char *from = fs_posix_file_path((FsPath){state, n}, &result);
    const char *to = from ? fs_posix_file_path((FsPath){target, m}, &result) : NULL;
    if (to) {
#ifdef __APPLE__
        int status = renamex_np(from, to, RENAME_EXCL);
#elif defined(SYS_renameat2)
        long status = syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, RENAME_NOREPLACE);
#else
        int status = -1; errno = ENOSYS;
#endif
        if (status < 0) { result.operation = FS_ERR_RENAME; result.code = errno; }
    }
#endif
    return fs_finish(state, result);
}

// meo:end
#ifdef _WIN32
#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x80
#endif
#define FS_INVALID ERROR_INVALID_PARAMETER
#define FS_LIMIT ERROR_INSUFFICIENT_BUFFER
#define FS_BUSY ERROR_BUSY
#else
#define FS_INVALID EINVAL
#define FS_LIMIT EFBIG
#define FS_BUSY EAGAIN
#endif

// meo:auto
/* FindFirst returns the first entry as well as a handle. Save a copy in
   the caller's entry buffer so no native pointer to it has to survive. */
static void *meoFsDirOpen(void *state, int64_t n, void *entry, int64_t count, int64_t bytes) {
    FsResult result = {0};
    FsPath path = {state, n};
    void *handle = NULL;
    if (count < 0 || bytes < 0) {
        result.operation = FS_ERR_LENGTH; result.code = FS_INVALID;
    } else {
#ifdef _WIN32
        wchar_t *name = fs_wide_path(path, &result);
        if (name) {
            size_t end = wcslen(name), length = end;
            if (name[end - 1] != L'\\' && name[end - 1] != L'/' &&
                !(end == 2 && name[1] == L':')) name[end++] = L'\\';
            name[end++] = L'*'; name[end] = 0;
            WIN32_FIND_DATAW data;
            _Static_assert(sizeof data <= 4096, "entry buffer too small");
            handle = FindFirstFileW(name, &data);
            if (handle == INVALID_HANDLE_VALUE) {
                DWORD error = GetLastError();
                handle = NULL;
                name[length] = 0;
                if (error == ERROR_FILE_NOT_FOUND) {
                    DWORD attributes = GetFileAttributesW(name);
                    error = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() :
                            attributes & FILE_ATTRIBUTE_DIRECTORY ? ERROR_SUCCESS : ERROR_DIRECTORY;
                }
                if (error) { result.operation = FS_ERR_LIST; result.code = error; }
            } else memcpy(entry, &data, sizeof data);
        }
#else
        const char *name = fs_posix_file_path(path, &result);
        if (name && !(handle = opendir(name))) { result.operation = FS_ERR_LIST; result.code = errno; }
#endif
    }
    result.kind = -result.operation;
    fs_finish(state, result);
    return handle;
}

static int meoFsDirClose(void *handle) {
#ifdef _WIN32
    return FindClose(handle) ? 0 : (int)GetLastError();
#else
    return closedir(handle) ? errno : 0;
#endif
}

static int64_t meoFsNext(void *handle, void *state, void *entry, int64_t first,
                         int64_t remaining, int64_t bytes) {
    FsResult result = {0};
    for (;;) {
#ifdef _WIN32
        WIN32_FIND_DATAW data;
        if (first) { memcpy(&data, entry, sizeof data); first = 0; }
        else if (!FindNextFileW(handle, &data)) {
            DWORD error = GetLastError();
            if (error != ERROR_NO_MORE_FILES) { result.operation = FS_ERR_LIST; result.code = error; }
            break;
        }
        if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..")) continue;
        int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, data.cFileName,
                                        -1, entry, 4096, NULL, NULL);
        if (!count) { result.operation = FS_ERR_ENCODING; result.code = GetLastError(); break; }
        size_t length = (size_t)count - 1;
#else
        errno = 0;
        struct dirent *item = readdir(handle);
        if (!item) {
            if (errno) { result.operation = FS_ERR_LIST; result.code = errno; }
            break;
        }
        const char *name = item->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        size_t length = strlen(name);
        if (!fs_utf8((const unsigned char *)name, length)) {
            result.operation = FS_ERR_ENCODING; result.code = EILSEQ; break;
        }
        if (length > 4096) { result.operation = FS_ERR_LIST; result.code = ENAMETOOLONG; break; }
        memcpy(entry, name, length);
#endif
        if (remaining <= 0 || length > (uint64_t)bytes) {
            result.operation = FS_ERR_LIMIT; result.code = FS_LIMIT; break;
        }
        return (int64_t)length;
    }
    return fs_finish(state, result);
}

// meo:end
// meo:auto
/* The request is copied before dispatch. The worker may publish chunks
   only while running. It never sees a Meo owner or managed string. */
#ifdef MEO_ASYNC_STREAM
#ifdef MEO_FILE_WORKERS
#define MEO_STREAM_WORKERS MEO_FILE_WORKERS
#endif
#ifdef MEO_FILE_REQUESTS
#define MEO_STREAM_REQUESTS MEO_FILE_REQUESTS
#endif
#ifdef MEO_FILE_BYTES
#define MEO_STREAM_BYTES MEO_FILE_BYTES
#endif
#endif

static int64_t meoFsBusyCode(void) { return FS_BUSY; }
static int64_t meoFsSetLimit(void *state, int64_t size, int64_t limit) {
    if (limit < 0) return fs_finish(state, (FsResult){.operation=FS_ERR_LENGTH, .code=FS_INVALID});
    memcpy((char *)state + size - sizeof limit, &limit, sizeof limit);
    return 0;
}

static int64_t meoFsWorker(uint8_t *state, int64_t size, void *sink) {
    if (size < 32 || !sink) return -6;
    FsReader reader = {.append = *(FsAppend *)sink, .sink = sink};
    int64_t limit;
    memcpy(&limit, state + size - sizeof limit, sizeof limit);
#ifdef MEO_FILE_POOL_PROBE
    meo_file_probe_before_read();
#endif
    if (!fs_reader_active(&reader)) return 0;
    fs_reader_init(&reader);
    void *file = fs_open_text(state, (size - 32) / 3, limit, &reader);
    if (!file) { fs_reader_close(&reader); return 0; }
    FsResult result = {0};
    for (;;) {
        unsigned char block[4096];
        int64_t capacity = limit < 4096 ? limit : 4096;
        int64_t got = fs_fill(&reader, file, state, block, 0, capacity, limit);
        if (got < 0) {
            result.operation = (int)-got;
            result.code = (unsigned long)meoFsField(state, 0);
            break;
        }
        if (got && !reader.append(sink, block, (size_t)got)) {
            result.operation = FS_ERR_BUSY; result.code = FS_BUSY; break;
        }
        if (got < capacity || got == limit) break;
        limit -= got;
    }
    fs_reader_close(&reader);
    result.close_code = (uint32_t)meoFsCloseText(file);
    result.close_failed = result.close_code != 0;
    result.kind = -result.operation;
    fs_finish(state, result);
    return 0;
}
// meo:end
#endif
