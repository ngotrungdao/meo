#include <windows.h>

#if PROCESS_FAILURE == 1
static HMODULE WINAPI process_test_load(LPCWSTR name, HANDLE file, DWORD flags) {
    (void)name;
    (void)file;
    (void)flags;
    SetLastError(ERROR_ACCESS_DENIED);
    return NULL;
}
#define LoadLibraryExW process_test_load
#elif PROCESS_FAILURE == 2
static HLOCAL WINAPI process_test_free(HLOCAL block) {
    HLOCAL result = LocalFree(block);
    if (result)
        return result;
    SetLastError(ERROR_ACCESS_DENIED);
    return (HLOCAL)1;
}
#define LocalFree process_test_free
#endif

#include "program.c"
