#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#define EQ(a,b) !wcscmp(a,L##b)
int wmain(int argc, wchar_t **argv) {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#else
#include <sys/types.h>
#include <unistd.h>
#define EQ(a,b) !strcmp(a,b)
int main(int argc, char **argv) {
#endif
    if (argc == 2 && (EQ(argv[1],"plain") || EQ(argv[1],"diagnostic"))) {
        if (fputs("ab\xc3\xa9" "12345", stdout) < 0 || fputs("1234567", stderr) < 0) return 11;
        return EQ(argv[1],"plain") ? 0 : 9;
    }
    if (argc == 2 && EQ(argv[1],"overflow")) return puts("too much") < 0;
    if (argc == 2 && EQ(argv[1],"error")) return fputs("abc", stderr) < 0;
    if (argc == 2 && EQ(argv[1],"wait")) {
#ifdef _WIN32
        STARTUPINFOW si = {0};
        PROCESS_INFORMATION pi = {0};
        si.cb = sizeof(si);
        WCHAR cmd[] = L"child delayed";
        if (!CreateProcessW(argv[0], cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return 13;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        Sleep(3000);
        return 0;
#else
        pid_t child = fork();
        if (child < 0) return 13;
        if (child) { sleep(3); return 0; }
#endif
    }
#ifdef _WIN32
    if (argc == 2 && EQ(argv[1], "delayed")) {
#else
    if (argc == 2 && EQ(argv[1], "wait")) {
#endif
        FILE *marker = fopen("started", "wb");
        if (!marker || fclose(marker)) return 14;
#ifdef _WIN32
        Sleep(1500);
#else
        sleep(2);
#endif
        marker = fopen("survived", "wb");
        if (!marker || fclose(marker)) return 15;
        return 0;
    }
    if (argc != 4 || !EQ(argv[1],"two words") || !EQ(argv[2],"") ||
        !EQ(argv[3],"quoted\"\u00e9") || !getenv("MEO_PRIVATE") ||
        strcmp(getenv("MEO_PRIVATE"),"child")) return 10;
    FILE *file = fopen("probe/main.meo", "rb");
    if (!file || fclose(file)) return 11;
    fputs("ok", stderr);
    int c;
    while ((c = getchar()) != EOF) putchar(c);
    return 7;
}
