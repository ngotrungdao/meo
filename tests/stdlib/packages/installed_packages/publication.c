/* Report a close error only after really closing the staged file. */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <stdlib.h>
#include <errno.h>
static int fail_close, fail_write, writes, closes;
#ifdef _WIN32
#include <windows.h>
static BOOL fake_close(HANDLE f) {
    ++closes;
    if (!CloseHandle(f)) abort();
    if (fail_close) { SetLastError(ERROR_WRITE_FAULT); return FALSE; }
    return TRUE;
}
static BOOL fake_write(HANDLE f, LPCVOID p, DWORD n, LPDWORD out, LPOVERLAPPED op) {
    if (++writes == 2 && fail_write) { SetLastError(ERROR_DISK_FULL); return FALSE; }
    return WriteFile(f, p, n > 1 ? 1 : n, out, op);
}
#define CloseHandle fake_close
#define WriteFile fake_write
#else
#include <unistd.h>
static int fake_close(int fd) {
    ++closes;
    if (close(fd)) abort();
    if (fail_close) { errno = EIO; return -1; }
    return 0;
}
static ssize_t fake_write(int fd, const void *p, size_t n) {
    if (++writes == 2 && fail_write) { errno = ENOSPC; return -1; }
    return write(fd, p, n > 1 ? 1 : n);
}
#define close fake_close
#define write fake_write
#endif
#include "filesystem/native/filesystem.h"

int main(int argc, char **argv) {
    if (argc != 2) return 10;
    int mode = atoi(argv[1]);
    fail_write = mode == 1;
    fail_close = mode == 1 || mode == 2;
    int64_t scratch[128] = {0}, work[4096] = {0};
    memcpy(scratch, "current", 7);
    int64_t result = fs_publish(scratch, 7, "new", 3, work, sizeof work, mode != 3);
    int expected = mode == 1 ? -FS_ERR_WRITE : mode == 2 ? -FS_ERR_CLOSE :
                   mode == 3 ? -FS_ERR_RENAME : 0;
    if (result != expected || closes != 1 || writes != (fail_write ? 2 : 3) ||
        meoFsField(scratch, 3) != fail_close) return 11;
    return 0;
}
