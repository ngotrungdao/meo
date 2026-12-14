#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

int main(void) {
    wchar_t backend[32768], library[32768], marker[32768];
    int argc, linking = 0, checked = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv || !GetEnvironmentVariableW(L"VO4_NATIVE_TEST_BACKEND", backend, 32768) ||
        !GetEnvironmentVariableW(L"VO4_NATIVE_TEST_LIBRARY", library, 32768) ||
        !GetEnvironmentVariableW(L"VO4_NATIVE_TEST_MARKER", marker, 32768))
        return 1;
    for (int i = 1; i < argc; i++)
        if (!wcscmp(argv[i], L"-nostdlib"))
            linking = 1;
    for (int i = 1; linking && i < argc; i++) {
        if (!wcsstr(argv[i], L"\\d0\\"))
            continue;
        HANDLE file = CreateFileW(argv[i], GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD error = file == INVALID_HANDLE_VALUE ? GetLastError() : 0;
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
        if (error != ERROR_SHARING_VIOLATION)
            return 2;
        file = CreateFileW(library, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD written;
        if (file == INVALID_HANDLE_VALUE || !WriteFile(file, "changed", 7, &written, NULL) ||
            written != 7 || !CloseHandle(file))
            return 3;
        file = CreateFileW(marker, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE || !WriteFile(file, "locked", 6, &written, NULL) ||
            written != 6 || !CloseHandle(file))
            return 4;
        checked = 1;
        break;
    }
    LocalFree(argv);
    if (linking && !checked)
        return 5;
    wchar_t *command = _wcsdup(GetCommandLineW());
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION process;
    startup.cb = sizeof(startup);
    if (!command || !CreateProcessW(backend, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process)) {
        free(command);
        return 6;
    }
    free(command);
    DWORD status = 1;
    if (WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return (int)status;
}
