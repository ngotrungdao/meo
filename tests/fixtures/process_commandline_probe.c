#include <windows.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static void *live;
static int fail_allocation, conversion_calls, fail_conversion;

static void *tracked_malloc(size_t size) {
    if (fail_allocation) return NULL;
    if (live) { fputs("unexpected live allocation\n", stderr); exit(97); }
    live = malloc(size);
    return live;
}

static void tracked_free(void *pointer) {
    if (!pointer) return;
    if (pointer != live) { fputs("untracked or double free\n", stderr); exit(97); }
    live = NULL;
    free(pointer);
}

static int WINAPI tracked_convert(UINT codepage, DWORD flags, LPCCH input, int input_length,
                                  LPWSTR output, int output_length) {
    if (++conversion_calls == fail_conversion) {
        SetLastError(ERROR_NO_UNICODE_TRANSLATION);
        return 0;
    }
    return MultiByteToWideChar(codepage, flags, input, input_length, output, output_length);
}

static void check_cleanup(void) {
    if (live) { fputs("command line allocation leaked\n", stderr); ExitProcess(98); }
}

#define malloc tracked_malloc
#define free tracked_free
#define MultiByteToWideChar tracked_convert
#define main generated_main
#include "program.c"

static MeoChildArg probe_arg(const char *s) { return (MeoChildArg){s, strlen(s)}; }
#undef main
#undef MultiByteToWideChar
#undef free
#undef malloc

static void require(int condition, const char *message) {
    if (!condition) { fprintf(stderr, "%s\n", message); exit(1); }
}

int main(int argc, char **argv) {
    if (atexit(check_cleanup)) return 99;
    MeoChildArg arguments[] = {
        probe_arg("C:\\Program Files\\app.exe"),
        probe_arg(""),
        probe_arg("two words"),
        probe_arg("quote\"inside"),
        probe_arg("backslash\\\"quote"),
        probe_arg("tail\\\\"),
        probe_arg("\xc3\xa9\xf0\x9f\x99\x82")
    };
    MeoProcessResult result = {0};
    if (argc > 1 && !strcmp(argv[1], "allocation")) {
        fail_allocation = 1;
        meo_process_command_line(arguments, 7, &result);
        return 1;
    }
    WCHAR *command = meo_process_command_line(arguments, 7, &result);
    require(command && !result.operation, "command line construction failed");
    HMODULE shell = LoadLibraryExW(L"shell32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    require(shell != NULL, "shell32 loading failed");
    MeoCommandLineToArgv parse = (MeoCommandLineToArgv)GetProcAddress(shell, "CommandLineToArgvW");
    require(parse != NULL, "argument parser unavailable");
    int count = 0;
    WCHAR **parsed = parse(command, &count);
    require(parsed && count == 7, "argument count mismatch");
    const WCHAR *expected[] = {
        L"C:\\Program Files\\app.exe", L"", L"two words", L"quote\"inside",
        L"backslash\\\"quote", L"tail\\\\", L"\x00e9\xd83d\xde42"
    };
    for (int i = 0; i < count; ++i)
        require(!wcscmp(parsed[i], expected[i]), "argument round trip mismatch");
    require(!LocalFree(parsed), "argument parser release failed");
    require(FreeLibrary(shell), "shell32 release failed");
    tracked_free(command);

    char boundary[32762];
    memset(boundary, 'x', sizeof(boundary));
    MeoChildArg maximum[] = { probe_arg("a"), { boundary, 32760 } };
    result = (MeoProcessResult){0};
    command = meo_process_command_line(maximum, 2, &result);
    require(command && wcslen(command) == 32766, "maximum command line rejected");
    tracked_free(command);
    maximum[1].length = 32761;
    result = (MeoProcessResult){0};
    command = meo_process_command_line(maximum, 2, &result);
    require(!command && result.operation && result.code == ERROR_FILENAME_EXCED_RANGE && !live,
            "oversized command line accepted or leaked");

    MeoChildArg invalid[] = { probe_arg("app.exe"), { "a\0b", 3 } };
    result = (MeoProcessResult){0};
    require(!meo_process_command_line(invalid, 2, &result) && result.operation &&
            result.code == ERROR_INVALID_PARAMETER && !live, "embedded NUL accepted");
    invalid[1] = (MeoChildArg){ "\xff", 1 };
    result = (MeoProcessResult){0};
    require(!meo_process_command_line(invalid, 2, &result) && result.operation &&
            result.code == ERROR_NO_UNICODE_TRANSLATION && !live, "invalid UTF-8 accepted");
    invalid[0] = probe_arg("bad\"name");
    result = (MeoProcessResult){0};
    require(!meo_process_command_line(invalid, 2, &result) && result.operation &&
            result.code == ERROR_INVALID_PARAMETER && !live, "invalid executable accepted");

    fail_conversion = conversion_calls + 8;
    result = (MeoProcessResult){0};
    require(!meo_process_command_line(arguments, 7, &result) && result.operation &&
            result.code == ERROR_NO_UNICODE_TRANSLATION && !live, "conversion failure leaked");
    puts("PASS Windows child argument quoting and cleanup");
    return 0;
}
