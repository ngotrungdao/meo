/* Inject OS refusals at the actual acquisition and publication boundaries.
   No elevated privileges or additional volume are needed. */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static BOOL deny_directory(LPCWSTR name, LPSECURITY_ATTRIBUTES attributes) {
    if (wcsstr(name, L"denied")) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return CreateDirectoryW(name, attributes);
}
#define CreateDirectoryW deny_directory
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
static int deny_directory(int fd, const char *name, mode_t mode) {
    if (!strcmp(name, "denied")) { errno = EACCES; return -1; }
    return mkdirat(fd, name, mode);
}
#define mkdirat deny_directory
#endif
#include "paths/native/meo_paths.h"
#ifdef _WIN32
static int WINAPI cross_volume(HANDLE h, int kind, void *record, DWORD bytes) {
    if (kind == 3) { SetLastError(ERROR_NOT_SAME_DEVICE); return FALSE; }
    return SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)kind, record, bytes);
}
#define GetProcAddress(h, key) (!strcmp(key,"SetFileInformationByHandle") ? (FARPROC)cross_volume : GetProcAddress(h,key))
#else
static int cross_volume(const char *from, const char *to) {
    (void)from; (void)to;
    errno = EXDEV;
    return -1;
}
#define rename cross_volume
#define link cross_volume
#endif
#include "filesystem/native/filesystem.h"
#ifndef _WIN32
#undef rename
#undef link
#endif

int main(void) {
    uint8_t *root = meoScratchCreate("root", 4);
    if (!root) return 1;
    int64_t folder = meoScratchAdd(root, 0, "dir", 3, 1);
    if (folder <= 0 || meoScratchAdd(root, folder, "denied", 6, 1) >= 0 ||
        meoScratchAdd(root, folder, "file", 4, 0) <= 0 ||
        meoScratchAdd(root, folder, "file", 4, 0) >= 0 ||
        meoScratchAdd(root, folder, "owned", 5, 0) <= 0) return 2;
    if (rename("root/dir/file", "old")) return 3;
    FILE *f = fopen("root/dir/file", "wb");
    if (!f || fputs("foreign", f) < 0 || fclose(f)) return 4;
    if (!meoScratchClose(root)) return 5;
    for (int replace = 0; replace <= 1; ++replace) {
        int64_t scratch[128] = {0}, work[4096] = {0};
        const char *path = replace ? "current" : "missing";
        strcpy((char *)scratch, path);
        if (fs_publish(scratch, strlen(path), "new", 3, work, sizeof work, replace) != -FS_ERR_RENAME) return 6;
#ifdef _WIN32
        if (meoFsField(scratch, 0) != ERROR_NOT_SAME_DEVICE) return 7;
#else
        if (meoFsField(scratch, 0) != EXDEV) return 7;
#endif
    }
    return 0;
}
