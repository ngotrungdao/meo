#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
static size_t live;
static int deny;
static void *tracked_calloc(size_t n,size_t s){if(deny && --deny==0)return NULL;void *p=calloc(n,s);if(p)++live;return p;}
static void *tracked_malloc(size_t n){if(deny && --deny==0)return NULL;void *p=malloc(n);if(p)++live;return p;}
static void tracked_free(void *p){if(p)--live;free(p);}
#define calloc tracked_calloc
#define malloc tracked_malloc
#define free tracked_free
#include "../host/native/host.h"
#undef calloc
#undef malloc
#undef free
int main(int argc,char **argv){
 if(argc!=2)return 2;
 if(!strcmp(argv[1],"--child"))return 7;
 if(!strcmp(argv[1],"--child-env")){const char *value=getenv("MEOW_HOST_ENV");return value&&!strcmp(value,"child")?7:8;}
 uint8_t *first=meowLockOpen(argv[1],(int64_t)strlen(argv[1]));if(!first)return 3;
 uint8_t *second=meowLockOpen(argv[1],(int64_t)strlen(argv[1]));if(second)return 4;
 meowLockDrop(first);if(live)return 5;
 uint8_t *third=meowLockOpen(argv[1],(int64_t)strlen(argv[1]));if(!third)return 6;
 meowLockDrop(third);if(live)return 7;
 uint8_t *reader=meowLockShare(argv[1],(int64_t)strlen(argv[1]));if(!reader)return 9;
 uint8_t *reader2=meowLockShare(argv[1],(int64_t)strlen(argv[1]));if(!reader2)return 10;
 if(meowLockOpen(argv[1],(int64_t)strlen(argv[1])))return 11;
 meowLockDrop(reader2);meowLockDrop(reader);if(live)return 12;
 if(meowRunConfigured("x\0/\0",4,0,NULL,0,1)!=-EINVAL||live)return 17;
 char invalid[]={ 'x',0,'/',0 };
 if(meowRunInherited(invalid,3,0)>=0||live)return 13;
 char command[131072];size_t n=strlen(argv[0])+1;
 if(n+10>sizeof command)return 14;
 memcpy(command,argv[0],n);memcpy(command+n,".\0--child",10);
 if(meowRunInherited(command,(int64_t)n+10,1)!=7||live)return 15;
 memcpy(command+n,".\0--child-env",14);
 const char environment[]="MEOW_HOST_ENV=child";
 if(meowRunConfigured(command,(int64_t)n+14,1,environment,sizeof environment,1)!=7||live)return 16;
 for(int n=1;n<=2;n++){deny=n;uint8_t *trial=meowLockOpen(argv[1],(int64_t)strlen(argv[1]));if(trial)meowLockDrop(trial);if(live)return 8;}
 puts("PASS Meow host lock ownership and zero live allocations");return 0;
}
