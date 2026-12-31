#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef MEOW_HOST_H
#define MEOW_HOST_H
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "interactive.h"
#ifdef _WIN32
#include <windows.h>
typedef struct { HANDLE handle; } MeowLock;
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
typedef struct { int fd; } MeowLock;
#endif
static int64_t meowMakeExecutable(const void *raw,int64_t n) {
 const char *path=raw;
 if(!path||n<1||n>131000||path[n]||memchr(path,0,(size_t)n))return EINVAL;
#ifndef _WIN32
 int file=open(path,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
 if(file<0)return errno;
 struct stat info;int result=0;
 if(fstat(file,&info))result=errno;
 else if(!S_ISREG(info.st_mode)||info.st_nlink!=1)result=EINVAL;
 else if(fchmod(file,0700))result=errno;
 if(close(file)&&!result)result=errno;
 return result;
#else
 return 0;
#endif
}
static uint8_t *meowLockMode(const void *raw,int64_t n,int shared) {
 const char *path=raw;
 if(n<1||n>131000||path[n]||memchr(path,0,(size_t)n)) return NULL;
 MeowLock *lock=calloc(1,sizeof *lock); if(!lock) return NULL;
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
static uint8_t *meowLockOpen(const void *p,int64_t n){return meowLockMode(p,n,0);}
static uint8_t *meowLockShare(const void *p,int64_t n){return meowLockMode(p,n,1);}
static void meowLockDrop(uint8_t *raw){MeowLock *lock=(MeowLock *)raw;if(!lock)return;
#ifdef _WIN32
 if(!CloseHandle(lock->handle))fputs("Meow cache lock cleanup failed\n",stderr);
#else
 if(close(lock->fd))fputs("Meow cache lock cleanup failed\n",stderr);
#endif
 free(lock);
}
static int64_t meowHostText(void *out,int64_t cap){
#ifdef _WIN32
 const char *value="windows-x64";
#elif defined(__linux__) && defined(__x86_64__)
 const char *value="linux-x64";
#elif defined(__APPLE__) && defined(__aarch64__)
 const char *value="macos-arm64";
#else
 const char *value="unsupported";
#endif
 size_t n=strlen(value);if(n>(size_t)cap)return -1;memcpy(out,value,n);return (int64_t)n;
}
#endif
