#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "tcc_windows.h"
#include "../host/windows/wide_format.h"

static const wchar_t *runtime_names[VO4_WINDOWS_RUNTIME_COUNT] = {
    L"crt1.o", L"msvcrt.def", L"kernel32.def", L"libtcc1.a", L"dllcrt1.o"
};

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

const wchar_t *vo4_windows_runtime_name(Vo4WindowsRuntimeFile file) {
    return file >= 0 && file < VO4_WINDOWS_RUNTIME_COUNT ? runtime_names[file] : NULL;
}

int vo4_windows_runtime_path(wchar_t *path, size_t capacity, Vo4WindowsRuntimeFile file) {
    const wchar_t *name = vo4_windows_runtime_name(file);
    if (!name || !capacity || capacity > 32768)
        return 0;
    DWORD length = GetModuleFileNameW(NULL, path, (DWORD)capacity);
    if (!length || length >= capacity)
        return 0;
    wchar_t *leaf = wcsrchr(path, L'\\');
    if (!leaf || (size_t)(leaf - path) + 32 >= capacity)
        return 0;
    int written = vo4_wide_format(leaf + 1, capacity - (size_t)(leaf + 1 - path),
                              L"tcc\\lib\\%ls", name);
    return written >= 0 && (size_t)written < capacity - (size_t)(leaf + 1 - path);
}

int vo4_windows_header_command(const Vo4WindowsCToolchain *toolchain, wchar_t *command, size_t capacity,
                               const wchar_t *source, const wchar_t *object, int strict) {
    if (!capacity)
        return 0;
    int written = vo4_wide_format(command, capacity, L"\"%ls\" %ls %ls-c -x c \"%ls\" -o \"%ls\"",
                              toolchain->executable, toolchain->c_standard, strict ? L"-Werror " : L"",
                              source, object);
    return written >= 0 && (size_t)written < capacity;
}

int vo4_windows_executable_command(const Vo4WindowsCToolchain *toolchain, wchar_t *command, size_t capacity,
                                   const wchar_t *source, const wchar_t *output,
                                   const wchar_t **libraries, size_t library_count,
                                   const wchar_t **runtime, int native) {
    if (!capacity)
        return 0;
    int used = vo4_wide_format(command, capacity, L"\"%ls\" %ls -Wl,--dynamicbase %ls-o \"%ls\" -x c \"%ls\"",
                           toolchain->executable, toolchain->c_standard, native ? L"-nostdlib " : L"",
                           output, source);
    if (used < 0 || (size_t)used >= capacity)
        return 0;
    if (native) {
        int added = vo4_wide_format(command + used, capacity - (size_t)used, L" -x none");
        if (added < 0 || (size_t)added >= capacity - (size_t)used)
            return 0;
        used += added;
        for (size_t i = 0; i < library_count; i++) {
            added = vo4_wide_format(command + used, capacity - (size_t)used, L" \"%ls\"", libraries[i]);
            if (added < 0 || (size_t)added >= capacity - (size_t)used)
                return 0;
            used += added;
        }
        added = vo4_wide_format(command + used, capacity - (size_t)used, L" \"%ls\" \"%ls\" \"%ls\" \"%ls\"",
                            runtime[VO4_WINDOWS_RUNTIME_CRT1], runtime[VO4_WINDOWS_RUNTIME_LIBTCC1],
                            runtime[VO4_WINDOWS_RUNTIME_MSVCRT], runtime[VO4_WINDOWS_RUNTIME_KERNEL32]);
        if (added < 0 || (size_t)added >= capacity - (size_t)used)
            return 0;
    }
    return 1;
}
