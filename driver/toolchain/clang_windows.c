#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "clang_windows.h"
#include "../host/windows/wide_format.h"

int meo_windows_compiler_directory(wchar_t *root, size_t capacity) {
    DWORD length = GetModuleFileNameW(NULL, root, (DWORD)capacity);
    if (!length || length >= capacity)
        return 0;
    wchar_t *leaf = wcsrchr(root, L'\\');
    if (!leaf)
        return 0;
    *leaf = 0;
    return 1;
}

int meo_windows_clang_toolchain(MeoWindowsClang *toolchain, wchar_t *executable,
                                wchar_t *linker, wchar_t *sysroot, size_t capacity) {
    wchar_t root[32768];
    if (!toolchain || !executable || !linker || !sysroot || !capacity || capacity > 32768)
        return 0;
    if (!meo_windows_compiler_directory(root, capacity))
        return 0;
    /* A relocated compiler may use an explicitly selected installed toolchain.
       Standard packages still resolve beside the compiler itself. */
    DWORD override_length = GetEnvironmentVariableW(L"MEO_TOOLCHAIN_ROOT", NULL, 0);
    if (override_length) {
        if (override_length > capacity)
            return 0;
        DWORD actual_length = GetEnvironmentVariableW(L"MEO_TOOLCHAIN_ROOT", root, (DWORD)capacity);
        if (!actual_length || actual_length >= capacity)
            return 0;
        if (!((root[0] && root[1] == L':' && (root[2] == L'\\' || root[2] == L'/')) ||
              (root[0] == L'\\' && root[1] == L'\\')))
            return 0;
    }
    if (meo_wide_format(executable, capacity, L"%ls\\llvm\\bin\\clang.exe", root) < 0 ||
        meo_wide_format(linker, capacity, L"%ls\\llvm\\bin\\ld.lld.exe", root) < 0 ||
        meo_wide_format(sysroot, capacity, L"%ls\\mingw", root) < 0)
        return 0;
    *toolchain = (MeoWindowsClang){executable, linker, sysroot};
    return 1;
}

wchar_t *meo_windows_clang_environment(void) {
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

int meo_windows_clang_witness_marker(unsigned char marker[32], char *prefix, size_t capacity) {
    static const char stem[] = "__meo_native_origin_";
    static const char digits[] = "0123456789abcdef";
    enum { USE_SYSTEM_PREFERRED_RNG = 2 };
    typedef LONG (WINAPI *RandomBytes)(void *, unsigned char *, ULONG, ULONG);
    if (!marker || !prefix || capacity < sizeof(stem) + 65) {
        fputs("could not prepare native provider witness\n", stderr);
        return 0;
    }
    HMODULE library = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) {
        fputs("could not load Windows random number provider\n", stderr);
        return 0;
    }
    FARPROC entry = GetProcAddress(library, "BCryptGenRandom");
    RandomBytes random = NULL;
    if (sizeof(random) == sizeof(entry))
        memcpy(&random, &entry, sizeof(random));
    unsigned char bytes[32];
    int ok = random && random(NULL, bytes, sizeof(bytes), USE_SYSTEM_PREFERRED_RNG) >= 0;
    if (!FreeLibrary(library))
        ok = 0;
    if (!ok) {
        fputs("could not generate native provider witness\n", stderr);
        return 0;
    }
    size_t pos = sizeof(stem) - 1;
    memcpy(prefix, stem, pos);
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        prefix[pos++] = digits[bytes[i] >> 4];
        prefix[pos++] = digits[bytes[i] & 15];
    }
    prefix[pos++] = '_';
    prefix[pos] = 0;
    memcpy(marker, bytes, sizeof(bytes));
    return 1;
}

int meo_windows_clang_run(const wchar_t *executable, wchar_t *command,
                          const wchar_t *directory, unsigned long *status) {
    if (!executable || !command || !status) {
        fputs("invalid Clang process arguments\n", stderr);
        return 0;
    }
    wchar_t *environment = meo_windows_clang_environment();
    if (!environment)
        return 0;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION process;
    startup.cb = sizeof(startup);
    int ok = CreateProcessW(executable, command, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT,
                            environment, directory, &startup, &process) != 0;
    DWORD create_error = ok ? ERROR_SUCCESS : GetLastError();
    free(environment);
    if (!ok) {
        fprintf(stderr, "could not start bundled Clang (Windows error %lu)\n", create_error);
        return 0;
    }
    DWORD exit_code = 1;
    ok = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
         GetExitCodeProcess(process.hProcess, &exit_code);
    if (!CloseHandle(process.hThread))
        ok = 0;
    if (!CloseHandle(process.hProcess))
        ok = 0;
    if (!ok) {
        fputs("could not wait for or close bundled Clang process\n", stderr);
        return 0;
    }
    *status = exit_code;
    return 1;
}

static int clang_header_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                size_t capacity, const wchar_t *source,
                                const wchar_t *object, int strict, int verify_arity) {
    if (!toolchain || !toolchain->executable || !toolchain->sysroot ||
        !command || !capacity || !source || !object)
        return 0;
    return meo_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"-std=c99 -Wno-deprecated-non-prototype -Wno-dll-attribute-on-redeclaration "
        L"%ls%ls-c -x c \"%ls\" -o \"%ls\"",
        toolchain->executable, toolchain->sysroot, strict ? L"-Werror " : L"",
        verify_arity ? L"-Xclang -verify=meoarity -Xclang -verify-ignore-unexpected=note " : L"",
        source, object) >= 0;
}

int meo_windows_clang_header_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                      size_t capacity, const wchar_t *source,
                                      const wchar_t *object, int strict) {
    return clang_header_command(toolchain, command, capacity, source, object, strict, 0);
}

int meo_windows_clang_header_arity_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                            size_t capacity, const wchar_t *source,
                                            const wchar_t *object) {
    return clang_header_command(toolchain, command, capacity, source, object, 1, 1);
}

int meo_windows_clang_dependencies_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                           size_t capacity, const wchar_t *source,
                                           const wchar_t *dependencies) {
    if (!toolchain || !toolchain->executable || !toolchain->sysroot ||
        !command || !capacity || !source || !dependencies)
        return 0;
    return meo_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"-std=c99 -M -MT __meo -MF \"%ls\" -x c \"%ls\"",
        toolchain->executable, toolchain->sysroot, dependencies, source) >= 0;
}

int meo_windows_clang_generated_command_profile(const MeoWindowsClang *toolchain, wchar_t *command,
                                                size_t capacity, const wchar_t *source,
                                                const wchar_t *object, int library,
                                                MeoBuildProfile profile) {
    if (!toolchain || !toolchain->executable || !toolchain->sysroot ||
        !command || !capacity || !source || !object ||
        (profile != MEO_BUILD_PROFILE_NORMAL && profile != MEO_BUILD_PROFILE_DEBUG))
        return 0;
    return meo_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"%ls-std=c99 %ls-c -x c \"%ls\" -o \"%ls\"",
        toolchain->executable, toolchain->sysroot,
        profile == MEO_BUILD_PROFILE_DEBUG ? L"-g -O0 -DMEO_RUNTIME_VALIDATE " : L"",
        library ? L"-DMEO_LIBRARY_RUNTIME " : L"-DMEO_WINDOWS_WMAIN ",
        source, object) >= 0;
}

int meo_windows_clang_generated_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                         size_t capacity, const wchar_t *source,
                                         const wchar_t *object, int library) {
    return meo_windows_clang_generated_command_profile(toolchain, command, capacity, source,
                                                       object, library,
                                                       MEO_BUILD_PROFILE_NORMAL);
}

int meo_windows_clang_executable_command_profile(const MeoWindowsClang *toolchain, wchar_t *command,
                                                 size_t capacity, const wchar_t *source,
                                                 const wchar_t *output, MeoBuildProfile profile) {
    if (!toolchain || !toolchain->executable || !toolchain->linker || !toolchain->sysroot ||
        !command || !capacity || !source || !output ||
        (profile != MEO_BUILD_PROFILE_NORMAL && profile != MEO_BUILD_PROFILE_DEBUG))
        return 0;
    return meo_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"--ld-path=\"%ls\" -rtlib=libgcc -static -municode -UUNICODE -DMEO_WINDOWS_WMAIN %ls-std=c99 -Wl,--dynamicbase "
        L"-o \"%ls\" -x c \"%ls\"",
        toolchain->executable, toolchain->sysroot, toolchain->linker,
        profile == MEO_BUILD_PROFILE_DEBUG ? L"-g -O0 -DMEO_RUNTIME_VALIDATE " : L"",
        output, source) >= 0;
}

int meo_windows_clang_executable_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                          size_t capacity, const wchar_t *source,
                                          const wchar_t *output) {
    return meo_windows_clang_executable_command_profile(toolchain, command, capacity, source,
                                                        output, MEO_BUILD_PROFILE_NORMAL);
}

int meo_windows_clang_native_command(const MeoWindowsClang *toolchain, wchar_t *command,
                                     size_t capacity, const wchar_t *object, const wchar_t *witness,
                                     const wchar_t *const *libraries, size_t count,
                                     const wchar_t *output, int library, int winsock) {
    if (!toolchain || !toolchain->executable || !toolchain->linker || !toolchain->sysroot ||
        !command || !capacity || !object || !output || (count && !libraries))
        return 0;
    int written = meo_wide_format(command, capacity,
        L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
        L"--ld-path=\"%ls\" -rtlib=libgcc -static -Wl,--dynamicbase -Wl,--icf=none "
        L"-Wl,--no-gc-sections %ls-o \"%ls\" -x none \"%ls\"",
        toolchain->executable, toolchain->sysroot, toolchain->linker, library ? L"-shared " : L"-municode ", output, object);
    if (written < 0)
        return 0;
    size_t used = (size_t)written;
    if (witness) {
        written = meo_wide_format(command + used, capacity - used, L" -x assembler \"%ls\" -x none", witness);
        if (written < 0)
            return 0;
        used += (size_t)written;
    }
    for (size_t i = 0; i < count; ++i) {
        if (!libraries[i])
            return 0;
        written = meo_wide_format(command + used, capacity - used, L" \"%ls\"", libraries[i]);
        if (written < 0)
            return 0;
        used += (size_t)written;
    }
    return !winsock || meo_wide_format(command + used, capacity - used, L" -lws2_32") >= 0;
}
