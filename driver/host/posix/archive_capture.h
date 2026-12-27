#ifndef MEO_POSIX_ARCHIVE_CAPTURE_H
#define MEO_POSIX_ARCHIVE_CAPTURE_H
#include "../../native/archive/archive_plan.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct { dev_t device; ino_t inode; } ArIdentity;
typedef struct {
    ArIdentity *members;
    size_t count, capacity;
    int root;
} ArDirectory;

static int ar_posix_at(void *context, uint64_t offset, unsigned char *data, size_t n) {
    if ((off_t)offset < 0 || (uint64_t)(off_t)offset != offset)
        return 0;
    ssize_t got;
    do {
        got = pread(*(int *)context, data, n, (off_t)offset);
    } while (got < 0 && errno == EINTR);
    return got == (ssize_t)n;
}

static int ar_seen(const ArDirectory *dir, const struct stat *st) {
    for (size_t i = 0; i < dir->count; ++i)
        if (st->st_ino == dir->members[i].inode && st->st_dev == dir->members[i].device)
            return 1;
    return 0;
}

static int ar_same_file(const struct stat *a, const struct stat *b) {
#ifdef __APPLE__
    struct timespec am = a->st_mtimespec, ac = a->st_ctimespec;
    struct timespec bm = b->st_mtimespec, bc = b->st_ctimespec;
#else
    struct timespec am = a->st_mtim, ac = a->st_ctim;
    struct timespec bm = b->st_mtim, bc = b->st_ctim;
#endif
    return a->st_ino && a->st_ino == b->st_ino && a->st_dev == b->st_dev &&
           a->st_size == b->st_size && a->st_nlink == 1 && b->st_nlink == 1 &&
           S_ISREG(b->st_mode) && am.tv_sec == bm.tv_sec && am.tv_nsec == bm.tv_nsec &&
           ac.tv_sec == bc.tv_sec && ac.tv_nsec == bc.tv_nsec;
}

/* Walk from a pinned directory, never following a component through a
   symlink. Only the current directory and its successor are open. */
static int ar_open_child(int parent, const char *path) {
    char copy[AR_PATH];
    strcpy(copy, path);
    char *name = copy;
    int fd = parent;
    for (;;) {
        char *slash = strchr(name, '/');
        if (slash)
            *slash = 0;
        int next = openat(fd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK |
                                    (slash ? O_DIRECTORY : 0));
        if (fd != parent && close(fd)) {
            if (next >= 0)
                close(next);
            return -1;
        }
        if (!slash || next < 0)
            return next;
        name = slash + 1;
        fd = next;
    }
}

static int ar_posix_read(void *context, const char *path, size_t expected, size_t budget,
                         unsigned char **out, size_t *size) {
    ArDirectory *dir = context;
    int fd = ar_open_child(dir->root, path);
    struct stat before, after;
    int ok = 0;
    if (fd < 0 || fstat(fd, &before) || !S_ISREG(before.st_mode) || !before.st_ino ||
        before.st_nlink != 1 || before.st_size <= 0 || (uintmax_t)before.st_size > budget ||
        (expected && (uintmax_t)before.st_size != expected) || ar_seen(dir, &before))
        goto done;
    *size = (size_t)before.st_size;
    *out = malloc(*size);
    if (!*out)
        goto done;
    for (size_t off = 0; off < *size;) {
        size_t chunk = *size - off;
        ssize_t n = read(fd, *out + off, chunk < 65536 ? chunk : 65536);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            goto done;
        off += (size_t)n;
    }
    if (fstat(fd, &after) || !ar_same_file(&before, &after))
        goto done;
    if (dir->count == dir->capacity) {
        size_t cap = dir->capacity ? dir->capacity * 2 : 8;
        if (cap <= dir->capacity || cap > SIZE_MAX / sizeof(*dir->members))
            goto done;
        ArIdentity *grown = realloc(dir->members, cap * sizeof(*dir->members));
        if (!grown)
            goto done;
        dir->members = grown;
        dir->capacity = cap;
    }
    dir->members[dir->count++] = (ArIdentity){before.st_dev, before.st_ino};
    ok = 1;
done:
    if (fd >= 0 && close(fd))
        ok = 0;
    return ok;
}

static int ar_posix_write(void *stream, const unsigned char *bytes, size_t size) {
    return fwrite(bytes, 1, size, stream) == size;
}

static unsigned char *ar_posix_finish(void *stream, size_t size) {
    int fd = fileno(stream);
    struct stat st;
    if (fflush(stream) || fstat(fd, &st) || st.st_size < 0 || (uintmax_t)st.st_size != size)
        return NULL;
    void *view = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    return view == MAP_FAILED ? NULL : view;
}

static int ar_posix_release(unsigned char *data, size_t mapped) {
    if (!mapped)
        free(data);
    else if (munmap(data, mapped)) {
        fputs("cannot release staged archive mapping\n", stderr);
        return 0;
    }
    return 1;
}

static int ar_posix_prepare(ArDirectory *dir, const char *path, const struct stat *info,
                            unsigned char **data, size_t *size, int darwin, ArCheck check, size_t *mapped) {
    ArBytes input = {*data, *size};
    if (!ar_extended(input))
        return 1;
    char *canonical = realpath(path, NULL);
    char *leaf = canonical ? strrchr(canonical, '/') : NULL;
    int ok = 0;
    ArStage stage = {NULL, ar_posix_write, ar_posix_finish, NULL, 0};
    struct stat current;
    if (!leaf || lstat(path, &current) || !ar_same_file(info, &current))
        goto done;
    *leaf++ = 0;
    int flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
#ifdef O_NOFOLLOW_ANY
    flags |= O_NOFOLLOW_ANY;
#else
    flags |= O_NOFOLLOW;
#endif
    dir->root = open(*canonical ? canonical : "/", flags);
    if (dir->root < 0) {
        fprintf(stderr, "cannot pin archive directory '%s': %s\n", canonical, strerror(errno));
        goto done;
    }
    ok = !fstatat(dir->root, leaf, &current, AT_SYMLINK_NOFOLLOW) && ar_same_file(info, &current) &&
         (stage.context = tmpfile()) != NULL &&
         !fcntl(fileno(stage.context), F_SETFD, FD_CLOEXEC) &&
         ar_normalize(input, darwin, dir, ar_posix_read, check, &stage);
    if (stage.context && fclose(stage.context))
        ok = 0;
    if (close(dir->root))
        ok = 0;
    dir->root = -1;
done:
    free(canonical);
    if (!ok) {
        fprintf(stderr, "invalid thin archive or unsupported archive '%s'\n", path);
        if (stage.view)
            ar_posix_release(stage.view, stage.size);
        return 0;
    }
    free(*data);
    *data = stage.view;
    *mapped = *size = stage.size;
    return 1;
}
#endif
