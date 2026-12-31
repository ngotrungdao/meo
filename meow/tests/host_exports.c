#define meowMakeExecutable privateMakeExecutable
#define meowLockOpen privateLockOpen
#define meowLockDrop privateLockDrop
#define meowHostText privateHostText
#define meowLockShare privateLockShare
#define meowRunInherited privateRunInherited
#define meowRunConfigured privateRunConfigured
#include "../host/native/host.h"
#undef meowLockOpen
#undef meowLockDrop
#undef meowHostText
#undef meowLockShare
#undef meowRunInherited
#undef meowRunConfigured
uint8_t *meowLockOpen(const void *p,int64_t n){return privateLockOpen(p,n);}
void meowLockDrop(uint8_t *p){privateLockDrop(p);}
int64_t meowHostText(void *p,int64_t n){return privateHostText(p,n);}
uint8_t *meowLockShare(const void *p,int64_t n){return privateLockShare(p,n);}
int64_t meowRunInherited(const void *p,int64_t n,int64_t count){return privateRunInherited(p,n,count);}
int64_t meowRunConfigured(const void *p,int64_t n,int64_t count,const void *e,int64_t s,int64_t c){return privateRunConfigured(p,n,count,e,s,c);}

#undef meowMakeExecutable
int64_t meowMakeExecutable(const void *p,int64_t n){return privateMakeExecutable(p,n);}
