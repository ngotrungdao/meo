#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "toolchain/tcc_windows.h"
#include "toolchain/clang_windows.h"
#include "host/windows/wide_format.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static int run_command(const wchar_t *executable, wchar_t *command, wchar_t *environment) {
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION process;
    DWORD status = 1;
    startup.cb = sizeof(startup);
    if (!CreateProcessW(executable, command, NULL, NULL, FALSE,
                        environment ? CREATE_UNICODE_ENVIRONMENT : 0,
                        environment, NULL, &startup, &process))
        return 0;
    int ok = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0 &&
             GetExitCodeProcess(process.hProcess, &status) && !status;
    if (!CloseHandle(process.hThread))
        ok = 0;
    if (!CloseHandle(process.hProcess))
        ok = 0;
    return ok;
}

static int isolated_environment(const wchar_t *environment) {
    int system_root = 0;
    for (const wchar_t *entry = environment; *entry; entry += wcslen(entry) + 1) {
        if (!wcsncmp(entry, L"SystemRoot=", 11) && entry[11])
            ++system_root;
        else if ((!wcsncmp(entry, L"TEMP=", 5) && entry[5]) ||
                 (!wcsncmp(entry, L"TMP=", 4) && entry[4]))
            continue;
        else
            return 0;
    }
    return system_root == 1;
}

int main(int argc, char **argv) {
    if (argc != 1 && (argc != 2 || strcmp(argv[1], "--run-clang")))
        return 2;
    Vo4WindowsCToolchain toolchain = {L"C:\\tool chain\\tcc.exe", L"-std=c99"};
    const wchar_t *libraries[] = {L"a lib.a", L"b.a"};
    const wchar_t *runtime[] = {L"crt1.o", L"msvcrt.def", L"kernel32.def", L"libtcc1.a"};
    const wchar_t *expected = L"\"C:\\tool chain\\tcc.exe\" -std=c99 -Wl,--dynamicbase "
                              L"-nostdlib -o \"out.exe\" -x c \"in.c\" -x none "
                              L"\"a lib.a\" \"b.a\" \"crt1.o\" \"libtcc1.a\" "
                              L"\"msvcrt.def\" \"kernel32.def\"";
    wchar_t command[512];
    wchar_t runtime_path[32768];
    wchar_t small[4];
    if (vo4_wide_format(small, 4, L"%ls", L"abc") != 3 || wcscmp(small, L"abc") ||
        vo4_wide_format(small, 3, L"%ls", L"abc") >= 0 || small[0] != 0 ||
        vo4_wide_format(small, 0, L"%ls", L"abc") >= 0) {
        fputs("bounded wide formatting failed\n", stderr);
        return 1;
    }
    for (int i = 0; i < VO4_WINDOWS_RUNTIME_COUNT; ++i) {
        const wchar_t *name = vo4_windows_runtime_name((Vo4WindowsRuntimeFile)i);
        if (!name || !vo4_windows_runtime_path(runtime_path, 32768, (Vo4WindowsRuntimeFile)i) ||
            !wcsstr(runtime_path, L"\\tcc\\lib\\") ||
            !wcsrchr(runtime_path, L'\\') || wcscmp(wcsrchr(runtime_path, L'\\') + 1, name)) {
            fputs("runtime path selection failed\n", stderr);
            return 1;
        }
    }
    if (vo4_windows_runtime_name(VO4_WINDOWS_RUNTIME_COUNT) ||
        vo4_windows_runtime_path(runtime_path, 32768, VO4_WINDOWS_RUNTIME_COUNT) ||
        vo4_windows_runtime_path(runtime_path, 1, VO4_WINDOWS_RUNTIME_CRT1)) {
        fputs("invalid runtime path accepted\n", stderr);
        return 1;
    }
    size_t length = wcslen(expected);
    if (!vo4_windows_executable_command(&toolchain, command, length + 1, L"in.c", L"out.exe",
                                        libraries, 2, runtime, 1) ||
        wcscmp(command, expected) ||
        vo4_windows_executable_command(&toolchain, command, length, L"in.c", L"out.exe",
                                       libraries, 2, runtime, 1) ||
        vo4_windows_executable_command(&toolchain, command, 0, L"in.c", L"out.exe",
                                       libraries, 2, runtime, 1)) {
        fputs("native executable command or length check failed\n", stderr);
        return 1;
    }
    expected = L"\"C:\\tool chain\\tcc.exe\" -std=c99 -Wl,--dynamicbase -o \"out.exe\" -x c \"in.c\"";
    if (!vo4_windows_executable_command(&toolchain, command, 512, L"in.c", L"out.exe",
                                        NULL, 0, NULL, 0) || wcscmp(command, expected)) {
        fputs("executable command failed\n", stderr);
        return 1;
    }
    expected = L"\"C:\\tool chain\\tcc.exe\" -std=c99 -Werror -c -x c \"input.c\" -o \"output.o\"";
    length = wcslen(expected);
    if (!vo4_windows_header_command(&toolchain, command, length + 1, L"input.c", L"output.o", 1) ||
        wcscmp(command, expected) ||
        vo4_windows_header_command(&toolchain, command, length, L"input.c", L"output.o", 1) ||
        vo4_windows_header_command(&toolchain, command, 0, L"input.c", L"output.o", 1)) {
        fputs("header command or length check failed\n", stderr);
        return 1;
    }
    Vo4WindowsClang clang = {L"C:\\tool chain\\clang.exe", L"C:\\tool chain\\ld.lld.exe",
                             L"C:\\tool chain\\mingw"};
    expected = L"\"C:\\tool chain\\clang.exe\" --no-default-config --target=x86_64-w64-windows-gnu "
               L"--sysroot=\"C:\\tool chain\\mingw\" -std=c99 -Wno-deprecated-non-prototype "
               L"-Werror -c -x c \"input.c\" -o \"output.o\"";
    length = wcslen(expected);
    if (!vo4_windows_clang_header_command(&clang, command, length + 1, L"input.c", L"output.o", 1) ||
        wcscmp(command, expected) ||
        vo4_windows_clang_header_command(&clang, command, length, L"input.c", L"output.o", 1) ||
        vo4_windows_clang_header_command(&clang, command, 0, L"input.c", L"output.o", 1)) {
        fputs("Clang header command or length check failed\n", stderr);
        return 1;
    }
    expected = L"\"C:\\tool chain\\clang.exe\" --no-default-config --target=x86_64-w64-windows-gnu "
               L"--sysroot=\"C:\\tool chain\\mingw\" --ld-path=\"C:\\tool chain\\ld.lld.exe\" "
               L"-rtlib=libgcc -static -std=c99 -Wl,--dynamicbase -o \"out.exe\" -x c \"in.c\"";
    length = wcslen(expected);
    if (!vo4_windows_clang_executable_command(&clang, command, length + 1, L"in.c", L"out.exe") ||
        wcscmp(command, expected) ||
        vo4_windows_clang_executable_command(&clang, command, length, L"in.c", L"out.exe") ||
        vo4_windows_clang_executable_command(&clang, command, 0, L"in.c", L"out.exe")) {
        fputs("Clang executable command or length check failed\n", stderr);
        return 1;
    }
    static wchar_t clang_path[32768], linker_path[32768], sysroot_path[32768];
    if (!vo4_windows_clang_toolchain(&clang, clang_path, linker_path, sysroot_path, 32768) ||
        !wcsstr(clang_path, L"\\llvm\\bin\\clang.exe") ||
        !wcsstr(linker_path, L"\\llvm\\bin\\ld.lld.exe") ||
        !wcsstr(sysroot_path, L"\\mingw") ||
        vo4_windows_clang_toolchain(&clang, clang_path, linker_path, sysroot_path, 1)) {
        fputs("Clang bundle path selection failed\n", stderr);
        return 1;
    }
    if (argc == 2) {
        const wchar_t *real_clang = _wgetenv(L"VO4_TEST_CLANG");
        const wchar_t *real_linker = _wgetenv(L"VO4_TEST_LINKER");
        const wchar_t *real_sysroot = _wgetenv(L"VO4_TEST_SYSROOT");
        const wchar_t *source = _wgetenv(L"VO4_TEST_SOURCE");
        const wchar_t *object = _wgetenv(L"VO4_TEST_OBJECT");
        const wchar_t *executable = _wgetenv(L"VO4_TEST_EXECUTABLE");
        static wchar_t real_command[32768];
        Vo4WindowsClang real = {real_clang, real_linker, real_sysroot};
        wchar_t *environment = vo4_windows_clang_environment();
        int ok = environment && isolated_environment(environment) &&
            real_clang && real_linker && real_sysroot && source && object && executable &&
            vo4_windows_clang_header_command(&real, real_command, 32768, source, object, 1) &&
            run_command(real_clang, real_command, environment) &&
            vo4_windows_clang_executable_command(&real, real_command, 32768, source, executable) &&
            run_command(real_clang, real_command, environment) &&
            vo4_wide_format(real_command, 32768, L"\"%ls\"", executable) >= 0 &&
            run_command(executable, real_command, NULL);
        free(environment);
        if (!ok) {
            fputs("Clang command execution failed\n", stderr);
            return 1;
        }
    }
    return 0;
}
