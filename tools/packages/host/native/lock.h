#ifndef MEO_PACKAGE_HOST_LOCK_H
#define MEO_PACKAGE_HOST_LOCK_H
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
typedef struct { HANDLE handle; } PackageLock;
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
typedef struct { int fd; } PackageLock;
#endif
static uint8_t *packageLockMode(const void *raw,int64_t n,int shared) {
 const char *path=raw;
 if(n<1||n>131000||path[n]||memchr(path,0,(size_t)n)) return NULL;
 PackageLock *lock=calloc(1,sizeof *lock); if(!lock) return NULL;
#ifdef _WIN32
 int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
 if(!count) {free(lock);return NULL;}
 WCHAR *p=calloc((size_t)count,sizeof *p); if(!p){free(lock);return NULL;}
 if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,p,count)){free(p);free(lock);return NULL;}
 lock->handle=CreateFileW(p,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_ALWAYS,FILE_FLAG_OPEN_REPARSE_POINT,NULL);free(p);
 if(lock->handle==INVALID_HANDLE_VALUE){free(lock);return NULL;}
 BY_HANDLE_FILE_INFORMATION info;
 if(!GetFileInformationByHandle(lock->handle,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||info.nNumberOfLinks!=1){CloseHandle(lock->handle);free(lock);return NULL;}
 OVERLAPPED ov={0};
 if(!LockFileEx(lock->handle,LOCKFILE_FAIL_IMMEDIATELY|(shared?0:LOCKFILE_EXCLUSIVE_LOCK),0,1,0,&ov)){CloseHandle(lock->handle);free(lock);return NULL;}
#else
 lock->fd=open(path,O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
 struct stat st;
 if(lock->fd<0){free(lock);return NULL;}
 if(fstat(lock->fd,&st)||!S_ISREG(st.st_mode)||st.st_nlink!=1||flock(lock->fd,(shared?LOCK_SH:LOCK_EX)|LOCK_NB)){close(lock->fd);free(lock);return NULL;}
#endif
 return (uint8_t *)lock;
}
static uint8_t *packageLockOpen(const void *p,int64_t n){return packageLockMode(p,n,0);}
static uint8_t *packageLockShare(const void *p,int64_t n){return packageLockMode(p,n,1);}
static int32_t packageLockDrop(uint8_t *raw) {
    PackageLock *lock = (PackageLock *)raw;
    if (!lock) return 0;
    int error = 0;
#ifdef _WIN32
    if (!CloseHandle(lock->handle)) error = (int)GetLastError();
#else
    int result;
#ifdef __APPLE__
    do { result = close(lock->fd); } while (result && errno == EINTR);
#else
    result = close(lock->fd);
#endif
    if (result) error = errno;
#endif
    free(lock);return error;
}

#endif
