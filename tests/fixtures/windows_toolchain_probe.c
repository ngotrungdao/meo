#include "toolchain/tcc_windows.h"
#include "host/windows/wide_format.h"
#include <stdio.h>
#include <wchar.h>

int main(void) {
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
    return 0;
}
