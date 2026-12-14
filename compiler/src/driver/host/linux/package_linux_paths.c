#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <iconv.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

wchar_t *package_wide(const char *text) {
    size_t length = strlen(text);
    if (length > SIZE_MAX / sizeof(wchar_t) - 1)
        return NULL;
    return convert_path(text, length + 1, (length + 1) * sizeof(wchar_t), "WCHAR_T", "UTF-8");
}

char *package_utf8(const wchar_t *text) {
    size_t length = wcslen(text);
    if (length > SIZE_MAX / 4 - 1 || length > SIZE_MAX / sizeof(wchar_t) - 1)
        return NULL;
    return convert_path(text, (length + 1) * sizeof(wchar_t), (length + 1) * 4, "UTF-8", "WCHAR_T");
}

void package_free_utf8_paths(const char **paths, size_t count) {
    if (!paths)
        return;
    for (size_t i = 0; i < count; ++i)
        free((void *)paths[i]);
    free(paths);
}

const char **package_utf8_paths(const wchar_t **paths, size_t count) {
    if (!count || count > SIZE_MAX / sizeof(char *))
        return NULL;
    const char **result = calloc(count, sizeof(*result));
    if (!result)
        return NULL;
    for (size_t i = 0; i < count; ++i) {
        result[i] = package_utf8(paths[i]);
        if (!result[i]) {
            package_free_utf8_paths(result, count);
            return NULL;
        }
    }
    return result;
}

wchar_t *package_join(const wchar_t *a, const wchar_t *b) {
    size_t n = wcslen(a), m = wcslen(b);
    if (m > SIZE_MAX / sizeof(wchar_t) - 2 ||
        n > SIZE_MAX / sizeof(wchar_t) - m - 2)
        return NULL;
    wchar_t *path = malloc((n + m + 2) * sizeof(*path));
    if (path) {
        wcscpy(path, a);
        if (n && path[n - 1] != L'/')
            path[n++] = L'/';
        wcscpy(path + n, b);
    }
    return path;
}

wchar_t *package_canonical(const wchar_t *path, int directory) {
    char *utf8 = package_utf8(path);
    char *resolved = utf8 ? realpath(utf8, NULL) : NULL;
    struct stat info;
    wchar_t *result = resolved && !stat(resolved, &info) &&
                      (directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode)) ?
                      package_wide(resolved) : NULL;
    free(resolved);
    free(utf8);
    return result;
}

int package_inside(const wchar_t *root, const wchar_t *path) {
    size_t length = wcslen(root);
    if (length == 1 && root[0] == L'/')
        return path[0] == L'/' && path[1] != 0;
    return !wcsncmp(root, path, length) && path[length] == L'/';
}

char *package_read_file(const wchar_t *path, int *length) {
    char *utf8 = package_utf8(path);
    FILE *file = utf8 ? fopen(utf8, "rb") : NULL;
    char *text = NULL;
    long size;
    free(utf8);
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

int package_relative_path(const wchar_t *path) {
    return *path && *path != L'/' && *path != L'\\' && !wcschr(path, L':');
}
