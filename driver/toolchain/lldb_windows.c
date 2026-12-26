#include "lldb_windows.h"
#include <windows.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int existing_file(const wchar_t *path) {
    if (!path || !*path)
        return 0;
    DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

int meo_windows_lldb_dap_find(wchar_t **result) {
    if (!result)
        return 0;
    *result = NULL;
    const wchar_t *override = _wgetenv(L"MEO_LLDB_DAP");
    if (override && *override) {
        if (!existing_file(override))
            return 0;
        *result = _wfullpath(NULL, override, 0);
        return *result != NULL;
    }
    wchar_t module[32768];
    DWORD length = GetModuleFileNameW(NULL, module, (DWORD)(sizeof(module) / sizeof(*module)));
    if (length && length < sizeof(module) / sizeof(*module)) {
        wchar_t *slash = wcsrchr(module, L'\\');
        if (slash) {
            *slash = L'\0';
            const wchar_t *const leaves[] = {L"llvm\\bin\\lldb-dap.exe", L"lldb-dap.exe"};
            for (size_t i = 0; i < sizeof(leaves) / sizeof(leaves[0]); ++i) {
                size_t a = wcslen(module), b = wcslen(leaves[i]);
                if (a > SIZE_MAX / sizeof(wchar_t) - b - 2)
                    continue;
                wchar_t *candidate = malloc((a + b + 2) * sizeof(*candidate));
                if (!candidate)
                    continue;
                memcpy(candidate, module, a * sizeof(*candidate));
                candidate[a] = L'\\';
                memcpy(candidate + a + 1, leaves[i], (b + 1) * sizeof(*candidate));
                if (existing_file(candidate)) {
                    *result = candidate;
                    return 1;
                }
                free(candidate);
            }
        }
    }
    wchar_t discovered[MAX_PATH];
    const wchar_t *path = _wgetenv(L"PATH");
    if (!path || !*path) return 0;
    DWORD found = SearchPathW(path, L"lldb-dap.exe", NULL,
                              (DWORD)(sizeof(discovered) / sizeof(*discovered)),
                              discovered, NULL);
    if (found && found < sizeof(discovered) / sizeof(*discovered) && existing_file(discovered)) {
        *result = _wcsdup(discovered);
        return *result != NULL;
    }
    return 0;
}
