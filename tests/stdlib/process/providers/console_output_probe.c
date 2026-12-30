#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include <stdio.h>
#include <errno.h>
#include <string.h>
static int writes, flushes, scenario, bad;
static int flush_bytes(FILE *stream) {
    ++flushes;
    if (stream != stdout) bad = 1;
    return scenario == 5 ? EOF : 0;
}
static int accept_bytes(const void *data, size_t n) {
    int second = writes++ != 0;
    if (writes > 2 || n != (second ? 2 : 4) || memcmp(data, second ? "st" : "test", n)) bad = 1;
    if (scenario == 2) return 0;
    if (scenario == 3) return 5;
    if (scenario == 4 && second) return -1;
    return 2;
}
#ifdef _WIN32
#include <windows.h>
static BOOL WINAPI probe_file(HANDLE h, const void *data, DWORD n, DWORD *sent, OVERLAPPED *over) {
    int result = accept_bytes(data, n);
    if (result < 0) { SetLastError(ERROR_WRITE_FAULT); return FALSE; }
    *sent = result;
    return TRUE;
}
#define WriteFile probe_file
#define GetConsoleMode(handle, mode) 0
#else
#include <unistd.h>
static ssize_t probe_write(int fd, const void *data, size_t n) {
    int result = accept_bytes(data, n);
    if (result < 0) errno = EIO;
    return result;
}
#define write probe_write
#endif
#define fflush flush_bytes
#include "console.h"

int main(void) {
    const int progress[] = {0, 4, 0, -1, 2, 0};
    const int attempts[] = {0, 2, 1, 1, 2, 0};
    for (scenario = 1; scenario <= 5; ++scenario) {
        writes = flushes = 0;
        int64_t offset;
        int64_t code = meo_console_write("test", 4, 0, NULL, &offset);
        if (bad || !!code != (scenario != 1) || offset != progress[scenario] ||
            writes != attempts[scenario] || flushes != 1) return scenario;
    }
    return 0;
}
