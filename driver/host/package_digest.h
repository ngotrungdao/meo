#ifndef MEO_PACKAGE_DIGEST_H
#define MEO_PACKAGE_DIGEST_H
/* Shared standard provider owns SHA-256; this adapter owns only file access. */
#include "../../stdlib/hash/native/hash.h"
#include <errno.h>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif
static int package_digest_bytes(const void *bytes,size_t size,char out[65]) {
    uint8_t *digest=meoDigestOpen();
    int ok=digest&&size<=268435456&&meoDigestAdd(digest,bytes,(int64_t)size,0,(int64_t)size)==0&&meoDigestFinish(digest,out)==0;
    meoDigestClose(digest);out[64]=0;return ok;
}
static int package_digest_file(const PackagePath *path,char out[65],uint64_t *budget) {
    uint8_t *digest=meoDigestOpen();if(!digest)return 0;
    unsigned char bytes[65536];int ok=1;uint64_t total=0;
#ifdef _WIN32
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    BY_HANDLE_FILE_INFORMATION info;
    if(file==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(file,&info)||
       (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))ok=0;
    while(ok){
        DWORD count=0;if(!ReadFile(file,bytes,sizeof bytes,&count,NULL)){ok=0;break;}if(!count)break;
        total+=count;
        if(total>268435456||total>*budget||meoDigestAdd(digest,bytes,count,0,count)){ok=0;break;}
    }
    if(file!=INVALID_HANDLE_VALUE&&!CloseHandle(file))ok=0;
#else
    int file=open(path,O_RDONLY|O_NONBLOCK|O_NOCTTY|O_NOFOLLOW|O_CLOEXEC);
    struct stat info;if(file<0||fstat(file,&info)||!S_ISREG(info.st_mode))ok=0;
    while(ok){
        ssize_t count=read(file,bytes,sizeof bytes);
        if(count<0&&errno==EINTR)continue;
        if(count<0){ok=0;break;}if(!count)break;
        total+=(uint64_t)count;
        if(total>268435456||total>*budget||meoDigestAdd(digest,bytes,count,0,count)){ok=0;break;}
    }
    if(file>=0&&close(file))ok=0;
#endif
    if(ok)ok=meoDigestFinish(digest,out)==0;
    meoDigestClose(digest);out[64]=0;
    if(ok)*budget-=total;
    return ok;
}
#endif
