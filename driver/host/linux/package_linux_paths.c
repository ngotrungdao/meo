#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <iconv.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

PackagePath *package_stdlib_path(void) {
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(NULL, &size);
    char *path = malloc(size);
    char *exe = path && !_NSGetExecutablePath(path, &size) ? realpath(path, NULL) : NULL;
    free(path);
#else
    char *exe = realpath("/proc/self/exe", NULL);
#endif
    char *leaf = exe ? strrchr(exe, '/') : NULL;
    if (leaf) leaf[1] = 0;
    char *result = leaf ? package_join(exe, "stdlib") : NULL;
    free(exe);
    return result;
}

static void *convert_path(const void *source, size_t input_size, size_t output_size,
                          const char *to, const char *from) {
    iconv_t converter = iconv_open(to, from);
    if (converter == (iconv_t)-1)
        return NULL;
    char *result = malloc(output_size);
    if (result) {
        char *input = (char *)source, *output = result;
        size_t in_left = input_size, out_left = output_size;
        if (iconv(converter, &input, &in_left, &output, &out_left) == (size_t)-1 || in_left) {
            free(result);
            result = NULL;
        }
    }
    if (iconv_close(converter)) {
        free(result);
        result = NULL;
    }
    return result;
}

PackagePath *package_path_from_utf8(const char *text) {
    /* ASCII is already valid UTF-8. Keep iconv for all other paths. */
    const unsigned char *s = (const unsigned char *)text;
    while (*s && *s < 128) ++s;
    if (!*s) {
        size_t size = (size_t)(s - (const unsigned char *)text) + 1;
        char *copy = malloc(size);
        if (copy) memcpy(copy, text, size);
        return copy;
    }
    size_t length = strlen(text);
    if (length == SIZE_MAX)
        return NULL;
    return convert_path(text, length + 1, length + 1, "UTF-8", "UTF-8");
}

char *package_path_to_utf8(const PackagePath *text) {
    return package_path_from_utf8(text);
}

PackagePath *package_join_utf8(const PackagePath *a, const char *b) {
    PackagePath *component = package_path_from_utf8(b);
    PackagePath *result = component ? package_join(a, component) : NULL;
    free(component);
    return result;
}

int package_path_equal(const PackagePath *a, const PackagePath *b) {
    return !strcmp(a, b);
}

PackagePath *package_join(const PackagePath *a, const PackagePath *b) {
    size_t n = strlen(a), m = strlen(b);
    if (m > SIZE_MAX - 2 || n > SIZE_MAX - m - 2)
        return NULL;
    PackagePath *path = malloc(n + m + 2);
    if (path) {
        memcpy(path, a, n);
        if (n && path[n - 1] != '/')
            path[n++] = '/';
        memcpy(path + n, b, m + 1);
    }
    return path;
}

PackagePath *package_canonical(const PackagePath *path, int directory) {
    char *resolved = realpath(path, NULL);
    struct stat info;
    PackagePath *result = resolved && !stat(resolved, &info) &&
                          (directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode)) ?
                          package_path_from_utf8(resolved) : NULL;
    free(resolved);
    return result;
}

/* Keep the wrapper outside the package. The driver closes the stream
   before Clang opens it, then removes the file and its private directory. */
FILE *package_open_unit(PackagePath **path) {
    *path = NULL;
    const char *temp = getenv("TMPDIR");
    char *root = package_canonical(temp && *temp ? temp : "/tmp", 1);
    char *directory = root ? package_join(root, "meo-unit-XXXXXX") : NULL;
    free(root);
    if (!directory || !mkdtemp(directory)) {
        free(directory);
        return NULL;
    }
    char *unit = package_join(directory, "unit.c");
    int fd = unit ? open(unit, O_WRONLY | O_CREAT | O_EXCL, 0600) : -1;
    FILE *file = fd >= 0 && !fcntl(fd, F_SETFD, FD_CLOEXEC) ? fdopen(fd, "wb") : NULL;
    if (file) {
        *path = unit;
    } else {
        if (fd >= 0) {
            if (close(fd)) fputs("cannot close staged C unit\n", stderr);
            if (unlink(unit)) fputs("cannot remove staged C unit\n", stderr);
        }
        if (rmdir(directory)) fputs("cannot remove C unit staging directory\n", stderr);
        free(unit);
    }
    free(directory);
    return file;
}

int package_remove_unit(PackagePath *path) {
    char *leaf = strrchr(path, '/');
    if (!leaf || strcmp(leaf, "/unit.c")) return 0;
    int ok = !unlink(path);
    *leaf = 0;
    if (rmdir(path)) ok = 0;
    *leaf = '/';
    return ok;
}

int package_inside(const PackagePath *root, const PackagePath *path) {
    size_t length = strlen(root);
    if (length == 1 && root[0] == '/')
        return path[0] == '/' && path[1] != 0;
    return !strncmp(root, path, length) && path[length] == '/';
}

char *package_read_file(const PackagePath *path, int *length) {
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOCTTY);
    if (fd < 0) return NULL;
    struct stat info;
    char *text = NULL;
    if (!fstat(fd, &info) && S_ISREG(info.st_mode) &&
        info.st_size >= 0 && info.st_size <= INT_MAX - 10) {
        size_t size = (size_t)info.st_size, used = 0;
        text = malloc(size + 1);
        while (text && used < size) {
            ssize_t n = read(fd, text + used, size - used);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            used += (size_t)n;
        }
        if (text && (used != size || memchr(text, 0, size))) {
            free(text);
            text = NULL;
        }
        if (text) {
            text[size] = 0;
            if (length) *length = (int)size;
        }
    }
    if (close(fd)) {
        free(text);
        text = NULL;
    }
    return text;
}

char *package_read_inside(const PackagePath *root, const PackagePath *path, int *length) {
    PackagePath *actual = package_canonical(path, 0);
    char *text = actual && package_inside(root, actual) ? package_read_file(actual, length) : NULL;
    free(actual);
    return text;
}

int package_relative_path(const PackagePath *path) {
    return *path && *path != '/' && *path != '\\' && !strchr(path, ':');
}

int package_replace_source(const char *path, const char *before, const char *after) {
    struct stat st;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 ||
        !(st.st_mode & 0222) || st.st_uid != geteuid()) return 0;
    char *tmp = malloc(strlen(path)+20);
    if (!tmp) return 0;
    sprintf(tmp, "%s.fmt.XXXXXX", path);
    int fd = mkstemp(tmp);
    if (fd < 0) { free(tmp); return 0; }
    size_t n = strlen(after), done = 0;
    while (done < n) {
        ssize_t part = write(fd, after+done, n-done);
        if (part < 0 && errno == EINTR) continue;
        if (part <= 0) break;
        done += (size_t)part;
    }
    int ok = done == n && !fchmod(fd, st.st_mode & 0777) && !fsync(fd);
    if (close(fd)) ok = 0;
    char *current = ok ? package_read_file(path, NULL) : NULL;
    ok = current && !strcmp(current, before) && !rename(tmp, path);
    if (!ok) unlink(tmp);
    free(current);
    free(tmp);
    return ok;
}
