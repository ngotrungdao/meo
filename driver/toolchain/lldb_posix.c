#define _XOPEN_SOURCE 700
#include "lldb_posix.h"
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <limits.h>
#endif

static int executable(const char *path) {
    struct stat info;
    return !stat(path, &info) && S_ISREG(info.st_mode) && !access(path, X_OK);
}

static char *join_path(const char *directory, const char *name) {
    size_t a = strlen(directory), b = strlen(name);
    if (a > SIZE_MAX - b - 2)
        return NULL;
    char *path = malloc(a + b + 2);
    if (!path)
        return NULL;
    memcpy(path, directory, a);
    path[a] = '/';
    memcpy(path + a + 1, name, b + 1);
    return path;
}

static char *installed_lldb_dap(void) {
    char *executable_path = NULL;
#if defined(__APPLE__)
    uint32_t capacity = 0;
    _NSGetExecutablePath(NULL, &capacity);
    if (capacity) {
        char *buffer = malloc(capacity);
        if (buffer && !_NSGetExecutablePath(buffer, &capacity))
            executable_path = realpath(buffer, NULL);
        free(buffer);
    }
#else
    executable_path = realpath("/proc/self/exe", NULL);
#endif
    if (!executable_path)
        return NULL;
    char *slash = strrchr(executable_path, '/');
    if (!slash) {
        free(executable_path);
        return NULL;
    }
    *slash = '\0';
    char *candidate = join_path(executable_path, "llvm/bin/lldb-dap");
    free(executable_path);
    if (!candidate || !executable(candidate)) {
        free(candidate);
        return NULL;
    }
    char *resolved = realpath(candidate, NULL);
    free(candidate);
    return resolved;
}

int meo_posix_lldb_dap_find(char **result) {
    if (!result)
        return 0;
    *result = NULL;
    const char *override = getenv("MEO_LLDB_DAP");
    if (override && *override) {
        if (!executable(override))
            return 0;
        *result = realpath(override, NULL);
        return *result != NULL;
    }
    *result = installed_lldb_dap();
    if (*result)
        return 1;
    const char *path = getenv("PATH");
    if (!path || !*path)
        return 0;
    static const char *const names[] = {"lldb-dap", "lldb-dap-23", "lldb-dap-22",
                                        "lldb-dap-21", "lldb-dap-20",
                                        "lldb-dap-19", "lldb-dap-18"};
    char *copy = strdup(path);
    if (!copy)
        return 0;
    for (char *cursor = copy; cursor;) {
        char *separator = strchr(cursor, ':');
        if (separator)
            *separator = '\0';
        if (*cursor) {
            for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
                char *candidate = join_path(cursor, names[i]);
                if (candidate && executable(candidate)) {
                    *result = realpath(candidate, NULL);
                    free(candidate);
                    free(copy);
                    return *result != NULL;
                }
                free(candidate);
            }
        }
        if (!separator)
            break;
        cursor = separator + 1;
    }
    free(copy);
    return 0;
}
