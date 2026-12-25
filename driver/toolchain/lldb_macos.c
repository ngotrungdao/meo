#include "lldb_macos.h"
#include "lldb_posix.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int vo4_macos_lldb_dap_find(char **result) {
    if (!result)
        return 0;
    *result = NULL;
    const char *override = getenv("VO4_LLDB_DAP");
    if (override && *override)
        return vo4_posix_lldb_dap_find(result);
    if (vo4_posix_lldb_dap_find(result))
        return 1;
    FILE *pipe = popen("/usr/bin/xcrun --find lldb-dap 2>/dev/null", "r");
    if (!pipe)
        return 0;
    char path[4096];
    char *found = fgets(path, (int)sizeof(path), pipe);
    int closed = pclose(pipe);
    if (!found || closed != 0)
        return 0;
    size_t length = strlen(path);
    while (length && (path[length - 1] == '\n' || path[length - 1] == '\r'))
        path[--length] = '\0';
    if (!length || access(path, X_OK))
        return 0;
    *result = strdup(path);
    return *result != NULL;
}
