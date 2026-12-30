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
#elif PROCESS_FAILURE == 3
static int loads, releases;
static HMODULE WINAPI process_test_load(LPCWSTR name, HANDLE file, DWORD flags) {
    if (!lstrcmpiW(name, L"shell32.dll")) {
        if (++loads == 1) {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
    }
    return LoadLibraryExW(name, file, flags);
}
static HLOCAL WINAPI process_test_free(HLOCAL block) {
    ++releases;
    return LocalFree(block);
}
#define LoadLibraryExW process_test_load
#define LocalFree process_test_free
#define main process_test_program
#endif

#include "program.c"

#if PROCESS_FAILURE == 3
#undef main
int main(void) {
    char copy[8];
    if (meoProcessCount() != -(int64_t)ERROR_NOT_ENOUGH_MEMORY) return 1;
    if (meoProcessCount() != 2 || releases != 1) return 2;
    for (int i = 0; i < 3; ++i) {
        if (meoProcessArgument(1, NULL, 0) != 1 ||
            meoProcessArgument(0, copy, sizeof(copy)) != 6 ||
            strcmp(copy, "alpha") || meoProcessCount() != 2) return 3;
        copy[0] = 0;
    }
    return loads == 2 && releases == 1 ? 0 : 4;
}
#endif
