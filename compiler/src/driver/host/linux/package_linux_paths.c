#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <iconv.h>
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

int package_inside(const PackagePath *root, const PackagePath *path) {
    size_t length = strlen(root);
    if (length == 1 && root[0] == '/')
        return path[0] == '/' && path[1] != 0;
    return !strncmp(root, path, length) && path[length] == '/';
}

char *package_read_file(const PackagePath *path, int *length) {
    FILE *file = fopen(path, "rb");
    char *text = NULL;
    long size;
    if (!file)
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (size = ftell(file)) >= 0 && size <= INT_MAX - 10 &&
        !fseek(file, 0, SEEK_SET)) {
        text = malloc((size_t)size + 1);
        if (text) {
            if (fread(text, 1, (size_t)size, file) != (size_t)size ||
                memchr(text, 0, (size_t)size)) {
                free(text);
                text = NULL;
            } else {
                text[size] = 0;
                if (length)
                    *length = (int)size;
            }
        }
    }
    if (fclose(file)) {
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
