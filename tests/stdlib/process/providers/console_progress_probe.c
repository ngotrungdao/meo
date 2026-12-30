/* Observe the exact suffix handed to the OS after short writes. */
#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include <stdio.h>
#include <errno.h>
#include <string.h>
static int flushed, calls, bad;
static int probe_flush(FILE *stream) {
    if (stream == stdout && !flushed++) { errno = EIO; return EOF; }
    return fflush(stream);
}
static int accept_part(const void *data, size_t n) {
    static const char *parts[] = {"visible", "ible", "abcd", "cd"};
    if (calls >= 4 || n != strlen(parts[calls]) || memcmp(data, parts[calls], n)) bad = 1;
    ++calls;
    return calls == 1 ? 3 : calls == 3 ? 2 : 0;
}
#ifdef _WIN32
#include <windows.h>
#include <io.h>
static BOOL WINAPI probe_write(HANDLE h, const void *data, DWORD n, DWORD *sent, OVERLAPPED *over) {
    if (h != (HANDLE)_get_osfhandle(1)) return WriteFile(h, data, n, sent, over);
    *sent = accept_part(data, n);
    if (*sent) return TRUE;
    SetLastError(ERROR_WRITE_FAULT);
    return FALSE;
}
#define WriteFile probe_write
#else
#include <unistd.h>
static ssize_t probe_write(int fd, const void *data, size_t n) {
    if (fd != 1) return write(fd, data, n);
    int sent = accept_part(data, n);
    if (sent) return sent;
    errno = EIO;
    return -1;
}
#define write probe_write
#endif
#define fflush probe_flush
#define main sample_main
#include "program.c"
#undef main

int main(void) {
    int status = sample_main();
    return status || calls != 4 || bad || meo_console_count;
}
