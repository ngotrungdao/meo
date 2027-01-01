#include "lldb_macos.h"
#include "lldb_posix.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int meo_macos_lldb_dap_find(char **result) {
    if (!result)
        return 0;
    *result = NULL;
    const char *override = getenv("MEO_LLDB_DAP");
    if (override && *override)
        return meo_posix_lldb_dap_find(result);
    if (meo_posix_lldb_dap_find(result))
        return 1;
    FILE *pipe = popen("/usr/bin/xcrun --find lldb-dap 2>/dev/null", "r");
    if (!pipe)
        return meo_posix_lldb_dap_find(result);
    char path[4096];
    char *found = fgets(path, (int)sizeof(path), pipe);
    int closed = pclose(pipe);
    if (!found || closed != 0)
        return meo_posix_lldb_dap_find(result);
    size_t length = strlen(path);
    while (length && (path[length - 1] == '\n' || path[length - 1] == '\r'))
        path[--length] = '\0';
    if (!length || access(path, X_OK))
        return meo_posix_lldb_dap_find(result);
    *result = strdup(path);
    return *result != NULL;
}
