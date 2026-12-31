#ifndef MEO_STD_PATHS_H
#define MEO_STD_PATHS_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#else
extern char *realpath(const char *, char *);
extern int lstat(const char *, struct stat *);
extern ssize_t readlink(const char *, char *, size_t);
#endif
#endif

static int64_t meoPathRandom(char *out) {
    unsigned char data[16];
#ifdef _WIN32
    HMODULE h = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) return -(int64_t)GetLastError();
    typedef NTSTATUS (WINAPI *RandomFn)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);
    RandomFn random_fn = (RandomFn)GetProcAddress(h, "BCryptGenRandom");
    int ok = random_fn && random_fn(NULL, data, sizeof data, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
    FreeLibrary(h);
    if (!ok) return -1;
#else
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -errno;
    size_t n = 0;
    while (n < sizeof data) {
        ssize_t got = read(fd, data+n, sizeof data-n);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        n += got;
    }
    if (close(fd) || n != sizeof data) return -1;
#endif
    for (int i = 0; i < 16; ++i) sprintf(out + i*2, "%02x", data[i]);
    return 32;
}

static int64_t meoPathQuery(int64_t mode, const void *input, int64_t n, void *output, int64_t cap) {
    const char *p = input;
    char *out = output;
    if (cap < 128 || n < 0 || p[n] || memchr(p, 0, n)) return -EINVAL;
    if (mode == 5) return meoPathRandom(out);
#ifdef _WIN32
    WCHAR *path = calloc(32768, sizeof *path);
    if (!path) return -ERROR_NOT_ENOUGH_MEMORY;
    HANDLE h = INVALID_HANDLE_VALUE;
    int64_t result = -ERROR_INVALID_NAME;
    DWORD used = 0;
    if (mode == 0) used = GetCurrentDirectoryW(32768, path);
    else if (mode == 1) used = GetModuleFileNameW(NULL, path, 32768);
    else {
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, path, 32768)) goto error;
        h = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS |
                        (mode == 2 ? 0 : FILE_FLAG_OPEN_REPARSE_POINT), NULL);
        if (h == INVALID_HANDLE_VALUE) goto error;
        if (mode == 2) used = GetFinalPathNameByHandleW(h, path, 32768, FILE_NAME_NORMALIZED);
        else {
            BY_HANDLE_FILE_INFORMATION info;
            if (!GetFileInformationByHandle(h, &info)) goto error;
            if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) goto done;
            if (mode == 3) result = snprintf(out, cap, "%lu:%lu:%lu", info.dwVolumeSerialNumber,
                                              info.nFileIndexHigh, info.nFileIndexLow);
            else result = snprintf(out, cap, "%lu", info.nNumberOfLinks);
            goto done;
        }
    }
    if (!used) goto error;
    if (used >= 32768) goto done;
    WCHAR *start = path;
    if (!wcsncmp(start, L"\\\\?\\UNC\\", 8)) { start += 6; *start = L'\\'; }
    else if (!wcsncmp(start, L"\\\\?\\", 4)) start += 4;
    for (WCHAR *x = start; *x; ++x) if (*x == L'\\') *x = L'/';
    result = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, start, -1, out, (int)cap, NULL, NULL);
    if (result) { --result; goto done; }
error:
    result = -(int64_t)GetLastError();
    if (!result) result = -1;
done:
    if (h != INVALID_HANDLE_VALUE && !CloseHandle(h) && result >= 0) result = -(int64_t)GetLastError();
    free(path);
    return result;
#else
    if (mode == 0) return getcwd(out, cap) ? (int64_t)strlen(out) : -errno;
    if (mode == 1) {
#ifdef __APPLE__
        uint32_t len = (uint32_t)cap;
        if (_NSGetExecutablePath(out, &len)) return -ENAMETOOLONG;
        p = out;
#else
        ssize_t len = readlink("/proc/self/exe", out, cap);
        return len < 0 ? -errno : len == cap ? -ENAMETOOLONG : len;
#endif
    }
    if (mode <= 2) {
        char full[PATH_MAX];
        if (!realpath(p, full)) return -errno;
        int64_t len = (int64_t)strlen(full);
        if (len <= cap) memcpy(out, full, len);
        return len <= cap ? len : -ENAMETOOLONG;
    }
    struct stat info;
    if (lstat(p, &info)) return -errno;
    if (S_ISLNK(info.st_mode)) return -ELOOP;
    if (mode == 3) return snprintf(out, cap, "%llu:%llu", (unsigned long long)info.st_dev,
                                   (unsigned long long)info.st_ino);
    return snprintf(out, cap, "%llu", (unsigned long long)info.st_nlink);
#endif
}

/* Each workspace entry keeps a live identity and its parent until all
   younger entries have been released. Never enumerate or delete strangers. */
typedef struct MeoScratchItem {
    struct MeoScratchItem *previous;
    int64_t id;
    int directory;
#ifdef _WIN32
    HANDLE held;
    BY_HANDLE_FILE_INFORMATION saved;
    WCHAR path[];
#else
    int parent, held;
    char name[];
#endif
} MeoScratchItem;

typedef struct {
    MeoScratchItem *last;
    int sealed, moved, published, private_tree;
#ifdef _WIN32
    HANDLE dir;
#else
    int dir;
    char name[];
#endif
} MeoScratchDirectory;

static int64_t meoScratchAdd(void *raw, int64_t parent, const void *src, int64_t n, int64_t directory) {
    MeoScratchDirectory *d = raw;
    const char *name = src;
    if (!d || d->sealed || d->moved || n < 1 || n > 131070 || name[n] || memchr(name, 0, n) ||
        strpbrk(name, "/\\:") || !strcmp(name, ".") || !strcmp(name, "..")) return -EINVAL;
    MeoScratchItem *base = d->last;
    while (base && base->id != parent) base = base->previous;
    if (parent && (!base || !base->directory)) return -EINVAL;
    if (d->last && d->last->id == INT64_MAX) return -ERANGE;
#ifdef _WIN32
    HANDLE folder = base ? base->held : d->dir;
    DWORD size = GetFinalPathNameByHandleW(folder, NULL, 0, FILE_NAME_NORMALIZED);
    if (!size || size > 32768) return -EINVAL;
    MeoScratchItem *item = calloc(1, sizeof(*item) + (size + n + 258) * sizeof(WCHAR));
    if (!item) return -ENOMEM;
    DWORD at = GetFinalPathNameByHandleW(folder, item->path, size, FILE_NAME_NORMALIZED);
    if (!at || at >= size) { free(item); return -EINVAL; }
    item->path[at++] = L'\\';
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, item->path + at, (int)n+1)) {
        free(item);
        return -EINVAL;
    }
    if (directory && !CreateDirectoryW(item->path, NULL)) {
        DWORD error = GetLastError();
        free(item);
        return -(int64_t)error;
    }
    item->held = CreateFileW(item->path, directory ? DELETE | FILE_READ_ATTRIBUTES : 0,
        FILE_SHARE_READ | FILE_SHARE_WRITE | (directory ? 0 : FILE_SHARE_DELETE), NULL,
        directory ? OPEN_EXISTING : CREATE_NEW,
        FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL), NULL);
    if (item->held == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        if (directory && !RemoveDirectoryW(item->path)) fputs("MEO workspace rollback failed\n", stderr);
        free(item);
        return -(int64_t)error;
    }
#else
    MeoScratchItem *item = calloc(1, sizeof(*item) + (size_t)n + 1);
    if (!item) return -ENOMEM;
    item->parent = base ? base->held : d->dir;
    memcpy(item->name, name, n+1);
    if (directory && mkdirat(item->parent, name, 0700)) {
        int error = errno;
        free(item);
        return -error;
    }
    int flags = O_NOFOLLOW | O_CLOEXEC | (directory ? O_RDONLY | O_DIRECTORY : O_CREAT | O_EXCL | O_RDWR);
    item->held = openat(item->parent, name, flags, 0600);
    if (item->held < 0) {
        int error = errno;
        if (directory && unlinkat(item->parent, name, AT_REMOVEDIR)) fputs("MEO workspace rollback failed\n", stderr);
        free(item);
        return -error;
    }
#endif
    item->directory = directory != 0;
    item->previous = d->last;
    item->id = d->last ? d->last->id + 1 : 1;
    d->last = item;
    return item->id;
}

static int meoScratchReleaseItem(MeoScratchItem *item) {
    int error = 0;
#ifdef _WIN32
    HANDLE target = item->held;
    if (!item->directory || item->held == INVALID_HANDLE_VALUE) {
        target = CreateFileW(item->path, DELETE | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | (item->directory ? FILE_FLAG_BACKUP_SEMANTICS : 0), NULL);
        BY_HANDLE_FILE_INFORMATION before = item->saved, after;
        if (target == INVALID_HANDLE_VALUE || (item->held != INVALID_HANDLE_VALUE && !GetFileInformationByHandle(item->held, &before)) ||
            !GetFileInformationByHandle(target, &after)) error = (int)GetLastError();
        else if (before.dwVolumeSerialNumber != after.dwVolumeSerialNumber ||
                 before.nFileIndexHigh != after.nFileIndexHigh || before.nFileIndexLow != after.nFileIndexLow)
            error = ERROR_INVALID_DATA;
    }
    FILE_DISPOSITION_INFO remove = {TRUE};
    if (!error && !SetFileInformationByHandle(target, FileDispositionInfo, &remove, sizeof remove))
        error = (int)GetLastError();
    if (target != item->held && target != INVALID_HANDLE_VALUE && !CloseHandle(target) && !error)
        error = (int)GetLastError();
    if (item->held != INVALID_HANDLE_VALUE && !CloseHandle(item->held) && !error) error = (int)GetLastError();
#else
    struct stat original, actual;
    if (fstat(item->held, &original) || fstatat(item->parent, item->name, &actual, AT_SYMLINK_NOFOLLOW))
        error = errno;
    else if (original.st_dev != actual.st_dev || original.st_ino != actual.st_ino) error = EINVAL;
    else if (unlinkat(item->parent, item->name, item->directory ? AT_REMOVEDIR : 0)) error = errno;
    if (close(item->held) && !error) error = errno;
#endif
    free(item);
    return error;
}

static uint8_t *meoScratchNew(const void *src, int64_t n, int tree) {
    if (n < 1 || n > 131070 || memchr(src, 0, n) || ((const char *)src)[n]) return NULL;
    size_t bytes = ((size_t)n + 257) * 2;
#ifdef _WIN32
    if (tree && bytes < 32768 * sizeof(WCHAR)) bytes = 32768 * sizeof(WCHAR);
#endif
    MeoScratchDirectory *d = calloc(1, sizeof(*d) + bytes);
    if (!d) return NULL;
#ifdef _WIN32
    WCHAR *path = (WCHAR *)(d+1);
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, path, (int)n+1) ||
        !CreateDirectoryW(path, NULL)) { free(d); return NULL; }
    d->dir = CreateFileW(path, DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (d->dir == INVALID_HANDLE_VALUE) {
        if (!RemoveDirectoryW(path)) fputs("MEO scratch setup cleanup failed\n", stderr);
        free(d);
        return NULL;
    }
#else
    memcpy(d->name, src, n+1);
    if (mkdir(d->name, 0700)) { free(d); return NULL; }
    d->dir = open(d->name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d->dir < 0) {
        if (rmdir(d->name)) fputs("MEO scratch setup cleanup failed\n", stderr);
        free(d);
        return NULL;
    }
#endif
    d->private_tree = tree;
    return (uint8_t *)d;
}

static uint8_t *meoScratchCreate(const void *src, int64_t n) {
    return meoScratchNew(src, n, 0);
}

/* This capability can only create a fresh tree. It cannot adopt an existing
   path. Children finish before release. No Meo allocations during unwinding. */
static uint8_t *meoScratchTreeCreate(const void *src, int64_t n) {
    return meoScratchNew(src, n, 1);
}

#ifdef _WIN32
static int meoTreeEmpty(WCHAR *path, size_t end, unsigned depth) {
    if (depth > 64 || end > 32764) return ERROR_FILENAME_EXCED_RANGE;
    path[end] = L'\\';
    path[end+1] = L'*';
    path[end+2] = 0;
    WIN32_FIND_DATAW item;
    HANDLE iter = FindFirstFileW(path, &item);
    path[end] = 0;
    if (iter == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND ? 0 : (int)error;
    }
    int first = 0;
    do {
        if (!wcscmp(item.cFileName, L".") || !wcscmp(item.cFileName, L"..")) continue;
        size_t length = wcslen(item.cFileName);
        if (end + length + 2 > 32768) { if (!first) first = ERROR_FILENAME_EXCED_RANGE; continue; }
        path[end] = L'\\';
        memcpy(path + end + 1, item.cFileName, (length + 1)*sizeof(WCHAR));
        HANDLE file = CreateFileW(path, DELETE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
            NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
        int error = 0;
        if (file == INVALID_HANDLE_VALUE) error = (int)GetLastError();
        else {
            BY_HANDLE_FILE_INFORMATION info;
            if (!GetFileInformationByHandle(file, &info)) error = (int)GetLastError();
            else if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) error = ERROR_INVALID_DATA;
            else if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                error = meoTreeEmpty(path, end + length + 1, depth + 1);
            else if (info.nNumberOfLinks != 1) error = ERROR_INVALID_DATA;
            /* Trusted children of this exclusively owned scratch tree can be
               read-only (for example Git objects). Clear that flag on the
               verified handle; never follow a link or modify a foreign path. */
            if (!error && (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY)) {
                FILE_BASIC_INFO attributes;
                if (!GetFileInformationByHandleEx(file, FileBasicInfo, &attributes, sizeof attributes))
                    error = (int)GetLastError();
                else {
                    attributes.FileAttributes &= ~FILE_ATTRIBUTE_READONLY;
                    if (!attributes.FileAttributes) attributes.FileAttributes = FILE_ATTRIBUTE_NORMAL;
                    if (!SetFileInformationByHandle(file, FileBasicInfo, &attributes, sizeof attributes))
                        error = (int)GetLastError();
                }
            }
            FILE_DISPOSITION_INFO remove = {TRUE};
            if (!error && !SetFileInformationByHandle(file, FileDispositionInfo, &remove, sizeof remove))
                error = (int)GetLastError();
            if (!CloseHandle(file) && !error) error = (int)GetLastError();
        }
        path[end] = 0;
        if (!first) first = error;
    } while (FindNextFileW(iter, &item));
    DWORD last = GetLastError();
    if (!first && last != ERROR_NO_MORE_FILES) first = (int)last;
    if (!FindClose(iter) && !first) first = (int)GetLastError();
    return first;
}
#else
static int meoTreeEmpty(int parent, unsigned depth) {
    if (depth > 64) return ELOOP;
    struct stat root;
    if (fstat(parent, &root)) return errno;
    int fd = openat(parent, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return errno;
    DIR *iter = fdopendir(fd);
    if (!iter) { int error = errno; close(fd); return error; }
    int first = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(iter);
        if (!entry) { if (!first) first = errno; break; }
        const char *name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        struct stat info, actual;
        int error = 0;
        if (fstatat(parent, name, &info, AT_SYMLINK_NOFOLLOW)) error = errno;
        else if (info.st_dev != root.st_dev) error = EXDEV;
        else if (S_ISDIR(info.st_mode)) {
            int child = openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
            if (child < 0) error = errno;
            else {
                if (fstat(child, &actual)) error = errno;
                else if (actual.st_dev != info.st_dev || actual.st_ino != info.st_ino) error = EINVAL;
                else error = meoTreeEmpty(child, depth + 1);
                if (!error && fstatat(parent, name, &actual, AT_SYMLINK_NOFOLLOW)) error = errno;
                if (!error && (actual.st_dev != info.st_dev || actual.st_ino != info.st_ino)) error = EINVAL;
                if (!error && unlinkat(parent, name, AT_REMOVEDIR)) error = errno;
                if (close(child) && !error) error = errno;
            }
        } else if (!S_ISREG(info.st_mode) || info.st_nlink != 1) error = EINVAL;
        else if (unlinkat(parent, name, 0)) error = errno;
        if (!first) first = error;
    }
    if (closedir(iter) && !first) first = errno;
    return first;
}
#endif

static int64_t meoScratchClear(void *raw) {
    MeoScratchDirectory *d = raw;
    if (!d || !d->private_tree || d->published || d->last) return EINVAL;
#ifdef _WIN32
    WCHAR *path = (WCHAR *)(d + 1);
    return meoTreeEmpty(path, wcslen(path), 0);
#else
    return meoTreeEmpty(d->dir, 0);
#endif
}

/* Move a private workspace once, without replacing an existing sibling.
   Keep cleanup armed until the caller commits its separate publication. */
static int64_t meoScratchExecutable(void *raw, int64_t id) {
    MeoScratchDirectory *d = raw;
    if (!d || d->moved || d->published) return EINVAL;
    MeoScratchItem *item = d->last;
    while (item && item->id != id) item = item->previous;
    if (!item || item->directory) return EINVAL;
#ifndef _WIN32
    if (fchmod(item->held, 0700)) return errno;
#endif
    return 0;
}

static int64_t meoScratchMove(void *raw, const void *src, int64_t n) {
    MeoScratchDirectory *d = raw;
    const char *name = src;
    if (!d || d->sealed || d->moved || n < 1 || n > 255 || name[n] || memchr(name, 0, n) ||
        strpbrk(name, "/\\:") || !strcmp(name, ".") || !strcmp(name, "..")) return EINVAL;
#ifdef _WIN32
    DWORD size = GetFinalPathNameByHandleW(d->dir, NULL, 0, FILE_NAME_NORMALIZED);
    if (!size || size > 32768) return EINVAL;
    DWORD bytes = (DWORD)(sizeof(FILE_RENAME_INFO) + (size + n + 2) * sizeof(WCHAR));
    FILE_RENAME_INFO *rename = calloc(1, bytes);
    if (!rename) return ENOMEM;
    WCHAR *path = rename->FileName;
    DWORD used = GetFinalPathNameByHandleW(d->dir, path, size, FILE_NAME_NORMALIZED);
    if (!used || used >= size) { free(rename); return EINVAL; }
    for (MeoScratchItem *it = d->last; it; it = it->previous) {
        if (wcsncmp(it->path, path, used) || it->path[used] != L'\\') { free(rename); return EINVAL; }
    }
    WCHAR *base = wcsrchr(path, L'\\');
    if (!base || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, base+1, (int)n+1)) {
        free(rename); return EINVAL;
    }
    size_t length = wcslen(path);
    rename->FileNameLength = (DWORD)(length * sizeof(WCHAR));
    /* Windows denies a directory rename while children are open.
       Snapshot identities first. Both rollback paths reopen by name and
       compare before deletion. Once sealed, never allow additional entries. */
    for (MeoScratchItem *it = d->last; it; it = it->previous) {
        if (!GetFileInformationByHandle(it->held, &it->saved)) {
            int error = (int)GetLastError();
            free(rename); return error;
        }
    }
    d->sealed = 1;
    for (MeoScratchItem *it = d->last; it; it = it->previous) {
        if (!CloseHandle(it->held)) {
            int error = (int)GetLastError();
            free(rename); return error;
        }
        it->held = INVALID_HANDLE_VALUE;
    }
    if (!SetFileInformationByHandle(d->dir, FileRenameInfo, rename, bytes)) {
        int error = (int)GetLastError();
        free(rename); return error;
    }
    for (MeoScratchItem *it = d->last; it; it = it->previous) {
        memmove(it->path + length, it->path + used, (wcslen(it->path + used)+1)*sizeof(WCHAR));
        memcpy(it->path, path, length*sizeof(WCHAR));
    }
    free(rename);
#else
    struct stat before, after;
    if (fstat(d->dir, &before) || lstat(d->name, &after)) return errno;
    if (before.st_ino != after.st_ino || before.st_dev != after.st_dev) return EINVAL;
    char *base = strrchr(d->name, '/');
    if (!base) return EINVAL;
    size_t prefix = (size_t)(base + 1 - d->name);
    char *dest = malloc(prefix + (size_t)n + 1);
    if (!dest) return ENOMEM;
    memcpy(dest, d->name, prefix);
    memcpy(dest + prefix, name, (size_t)n+1);
#ifdef __APPLE__
    int rc = renamex_np(d->name, dest, RENAME_EXCL);
#else
    extern int renameat2(int, const char *, int, const char *, unsigned int);
    int rc = renameat2(AT_FDCWD, d->name, AT_FDCWD, dest, 1u);
#endif
    if (rc) { int code = errno; free(dest); return code; }
    memcpy(d->name, dest, prefix+(size_t)n+1);
    free(dest);
#endif
    d->moved = 1;
    return 0;
}

static int64_t meoScratchKeep(void *raw) {
    MeoScratchDirectory *d = raw;
    if (!d || !d->moved || d->published) return EINVAL;
    d->published = 1;
    return 0;
}

static int meoScratchClose(uint8_t *raw) {
    MeoScratchDirectory *d = (MeoScratchDirectory *)raw;
    int first = 0;
    if (d->private_tree) first = (int)meoScratchClear(d);
    while (d->last) {
        MeoScratchItem *item = d->last;
        d->last = item->previous;
        int error = 0;
        if (d->published) {
#ifdef _WIN32
            if (item->held != INVALID_HANDLE_VALUE && !CloseHandle(item->held)) error = (int)GetLastError();
#else
            if (close(item->held)) error = errno;
#endif
            free(item);
        } else error = meoScratchReleaseItem(item);
        if (!first) first = error;
    }
    int code = 0;
#ifdef _WIN32
    FILE_DISPOSITION_INFO info = {TRUE};
    if (!d->published && !SetFileInformationByHandle(d->dir, FileDispositionInfo, &info, sizeof info))
        code = (int)GetLastError();
    if (!CloseHandle(d->dir) && !code) code = (int)GetLastError();
#else
    struct stat actual, original;
    if (d->published) code = 0;
    else if (fstat(d->dir, &original) || lstat(d->name, &actual)) code = errno;
    else if (original.st_dev != actual.st_dev || original.st_ino != actual.st_ino) code = EINVAL;
    else if (rmdir(d->name)) code = errno;
    if (close(d->dir) && !code) code = errno;
#endif
    free(d);
    return first ? first : code;
}
#endif
