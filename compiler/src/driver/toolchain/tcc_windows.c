#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "tcc_windows.h"

int vo4_windows_c_toolchain(Vo4WindowsCToolchain *toolchain, wchar_t *path, size_t capacity) {
    if (!capacity || capacity > 32768)
        return 0;
    DWORD length = GetModuleFileNameW(NULL, path, (DWORD)capacity);
    if (!length || length >= capacity)
        return 0;
    wchar_t *leaf = wcsrchr(path, L'\\');
    if (!leaf || (size_t)(leaf - path) + 13 >= capacity)
        return 0;
    wcscpy(leaf + 1, L"tcc\\tcc.exe");
    toolchain->executable = path;
    toolchain->c_standard = L"-std=c99";
    return 1;
}
