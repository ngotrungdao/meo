#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "clang_windows.h"
#include "../host/windows/wide_format.h"

int vo4_windows_clang_toolchain(Vo4WindowsClang *toolchain, wchar_t *executable,
                                wchar_t *linker, wchar_t *sysroot, size_t capacity) {
    wchar_t root[32768];
    if (!toolchain || !executable || !linker || !sysroot || !capacity || capacity > 32768)
        return 0;
    DWORD length = GetModuleFileNameW(NULL, root, (DWORD)capacity);
    if (!length || length >= capacity)
        return 0;
    wchar_t *leaf = wcsrchr(root, L'\\');
    if (!leaf)
        return 0;
    *leaf = 0;
    if (vo4_wide_format(executable, capacity, L"%ls\\llvm\\bin\\clang.exe", root) < 0 ||
        vo4_wide_format(linker, capacity, L"%ls\\llvm\\bin\\ld.lld.exe", root) < 0 ||
        vo4_wide_format(sysroot, capacity, L"%ls\\mingw", root) < 0)
        return 0;
    *toolchain = (Vo4WindowsClang){executable, linker, sysroot};
    return 1;
}

wchar_t *vo4_windows_clang_environment(void) {
    static const wchar_t *names[] = {L"SystemRoot", L"TEMP", L"TMP"};
    DWORD lengths[3];
    size_t size = 1;
    for (size_t i = 0; i < 3; ++i) {
        SetLastError(ERROR_SUCCESS);
        lengths[i] = GetEnvironmentVariableW(names[i], NULL, 0);
        if (!lengths[i]) {
            DWORD error = GetLastError();
            if (i == 0 || (error != ERROR_SUCCESS && error != ERROR_ENVVAR_NOT_FOUND))
                goto fail;
            continue;
        }
        size_t name_length = wcslen(names[i]);
        if (size > SIZE_MAX - name_length - 1 - lengths[i])
            goto fail;
        size += name_length + 1 + lengths[i];
    }
    if (size > SIZE_MAX / sizeof(wchar_t))
        goto fail;
    wchar_t *environment = malloc(size * sizeof(*environment));
    if (!environment)
        goto fail;
    wchar_t *next = environment;
    for (size_t i = 0; i < 3; ++i) {
        if (!lengths[i])
            continue;
        size_t name_length = wcslen(names[i]);
        wmemcpy(next, names[i], name_length);
        next += name_length;
        *next++ = L'=';
        DWORD written = GetEnvironmentVariableW(names[i], next, lengths[i]);
        if (!written || written >= lengths[i]) {
            free(environment);
            goto fail;
        }
        next += written + 1;
    }
    *next = 0;
    return environment;
fail:
    fputs("could not prepare isolated Clang environment\n", stderr);
    return NULL;
}

int vo4_windows_clang_header_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                      size_t capacity, const wchar_t *source,
                                      const wchar_t *object, int strict) {
    if (!toolchain || !toolchain->executable || !toolchain->sysroot ||
        !command || !capacity || !source || !object)
        return 0;
    return vo4_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"-std=c99 -Wno-deprecated-non-prototype %ls-c -x c \"%ls\" -o \"%ls\"",
        toolchain->executable, toolchain->sysroot, strict ? L"-Werror " : L"", source, object) >= 0;
}

int vo4_windows_clang_executable_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                          size_t capacity, const wchar_t *source,
                                          const wchar_t *output) {
    if (!toolchain || !toolchain->executable || !toolchain->linker || !toolchain->sysroot ||
        !command || !capacity || !source || !output)
        return 0;
    return vo4_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"--ld-path=\"%ls\" -rtlib=libgcc -static -std=c99 -Wl,--dynamicbase "
        L"-o \"%ls\" -x c \"%ls\"",
        toolchain->executable, toolchain->sysroot, toolchain->linker, output, source) >= 0;
}
