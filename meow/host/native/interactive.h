#ifndef MEOW_INTERACTIVE_H
#define MEOW_INTERACTIVE_H
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static volatile LONG meow_interrupted;
static BOOL WINAPI meow_interrupt(DWORD event) {
    if(event==CTRL_C_EVENT||event==CTRL_BREAK_EVENT){InterlockedExchange(&meow_interrupted,1);return TRUE;}
    return FALSE;
}
static WCHAR *meow_wide(const char *text) {
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,NULL,0);
    if(!n)return NULL;
    WCHAR *out=calloc((size_t)n,sizeof *out);
    if(out&&!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,out,n)){free(out);return NULL;}
    return out;
}
static size_t meow_quote(WCHAR *out,const WCHAR *arg) {
    size_t at=0;out[at++]=L'"';
    while(*arg){
        size_t slashes=0;while(*arg==L'\\'){++slashes;++arg;}
        size_t copies=(*arg==L'"'||!*arg)?slashes*2:slashes;
        while(copies--)out[at++]=L'\\';
        if(*arg==L'"')out[at++]=L'\\';
        if(*arg)out[at++]=*arg++;
    }
    out[at++]=L'"';return at;
}
static int meow_environment_order(const void *a,const void *b){
    int result=CompareStringOrdinal(*(WCHAR *const*)a,-1,*(WCHAR *const*)b,-1,TRUE);
    return result==CSTR_LESS_THAN?-1:result==CSTR_GREATER_THAN?1:0;
}
#else
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <time.h>
static volatile sig_atomic_t meow_interrupted;
static void meow_interrupt(int signal_number){meow_interrupted=signal_number;}
#endif

/* Exact argv and inherited binary stdio. Policy, provider selection and
   project orchestration stay in Meo. All host resources have one exit path. */
static int64_t meowRunConfigured(const void *raw,int64_t size,int64_t count,
                                 const void *raw_env,int64_t env_size,int64_t env_count) {
    if(!raw||size<3||size>16777216||count<0||count>4096)return -EINVAL;
    if(env_count < -1||env_count>4096||env_size<0||env_size>1048576||(env_size&&!raw_env)||(env_count>0&&!env_size)||(env_count<0&&env_size))return -EINVAL;
    char **environment=env_count>=0?calloc((size_t)env_count+1,sizeof *environment):NULL;
    if(env_count>=0&&!environment)return -ENOMEM;
    const char *env_at=raw_env,*env_end=env_size?env_at+env_size:env_at;
    for(int64_t i=0;i<env_count;i++){
        const char *zero=memchr(env_at,0,(size_t)(env_end-env_at));
        if(!zero||!memchr(env_at,'=',(size_t)(zero-env_at))){free(environment);return -EINVAL;}
        environment[i]=(char*)env_at;env_at=zero+1;
    }
    if(env_count>=0&&env_at!=env_end){free(environment);return -EINVAL;}
    const char *data=raw,*end=data+size,*at=data;
    char **args=calloc((size_t)count+2,sizeof *args);
    if(!args){free(environment);return -ENOMEM;}
    const char *cwd=NULL;
    for(int64_t i=0;i<count+2;i++){
        const char *zero=memchr(at,0,(size_t)(end-at));
        if(!zero){free(args);free(environment);return -EINVAL;}
        if(i==0)args[0]=(char*)at;
        else if(i==1)cwd=at;
        else args[i-1]=(char*)at;
        at=zero+1;
    }
    if(at!=end||!args[0][0]||!cwd[0]){free(args);free(environment);return -EINVAL;}
    int64_t result=0;
#ifdef _WIN32
    WCHAR *exe=meow_wide(args[0]),*dir=meow_wide(cwd);
    size_t capacity=(size_t)size*2+(size_t)count*3+8;
    WCHAR *command=calloc(capacity,sizeof *command);
    WCHAR *env_block=NULL,*env_words=NULL;WCHAR **env_entries=NULL;
    HANDLE inherited[3]={NULL,NULL,NULL},job=NULL;
    STARTUPINFOEXW start;memset(&start,0,sizeof start);start.StartupInfo.cb=sizeof start;
    PROCESS_INFORMATION child;memset(&child,0,sizeof child);
    SIZE_T bytes=0;int attributes=0,handler=0;
    if(!exe||!dir||!command){result=-ENOMEM;goto done;}
    if(env_count>=0){
        env_words=calloc((size_t)env_size+2,sizeof *env_words);
        env_block=calloc((size_t)env_size+2,sizeof *env_block);
        env_entries=calloc((size_t)env_count+1,sizeof *env_entries);
        if(!env_words||!env_block||!env_entries){result=-ENOMEM;goto done;}
        int written=env_size?MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw_env,(int)env_size,env_words,(int)env_size+1):0;
        if(env_size&&!written){result=-ERROR_NO_UNICODE_TRANSLATION;goto done;}
        WCHAR *word=env_words;
        for(int64_t i=0;i<env_count;i++){env_entries[i]=word;word+=wcslen(word)+1;}
        /* Windows names ignore case. Explicit later overrides win. */
        size_t kept=0;
        for(int64_t i=0;i<env_count;i++){
            WCHAR *equal=wcschr(env_entries[i]+1,L'=');size_t key=equal?(size_t)(equal-env_entries[i]):0;
            if(!key){result=-EINVAL;goto done;}
            int shadowed=0;
            for(int64_t j=i+1;j<env_count;j++){
                WCHAR *other=wcschr(env_entries[j]+1,L'=');
                if(other&&(size_t)(other-env_entries[j])==key&&CompareStringOrdinal(env_entries[i],(int)key,env_entries[j],(int)key,TRUE)==CSTR_EQUAL){shadowed=1;break;}
            }
            if(!shadowed)env_entries[kept++]=env_entries[i];
        }
        qsort(env_entries,kept,sizeof *env_entries,meow_environment_order);
        size_t offset=0;
        for(size_t i=0;i<kept;i++){size_t n=wcslen(env_entries[i])+1;memcpy(env_block+offset,env_entries[i],n*sizeof *env_block);offset+=n;}
    }
    size_t used=0;
    for(int64_t i=0;i<=count;i++){
        WCHAR *arg=meow_wide(args[i]);
        if(!arg){result=-ERROR_NO_UNICODE_TRANSLATION;goto done;}
        if(i)command[used++]=L' ';
        used+=meow_quote(command+used,arg);free(arg);
    }
    if(used>=32767){result=-E2BIG;goto done;}
    for(int i=0;i<3;i++){
        DWORD which=i==0?STD_INPUT_HANDLE:i==1?STD_OUTPUT_HANDLE:STD_ERROR_HANDLE;
        if(!DuplicateHandle(GetCurrentProcess(),GetStdHandle(which),GetCurrentProcess(),
                            &inherited[i],0,TRUE,DUPLICATE_SAME_ACCESS)){result=-(int64_t)GetLastError();goto done;}
    }
    InitializeProcThreadAttributeList(NULL,1,0,&bytes);
    start.lpAttributeList=malloc(bytes);
    if(!start.lpAttributeList){result=-ENOMEM;goto done;}
    if(!InitializeProcThreadAttributeList(start.lpAttributeList,1,0,&bytes)){result=-(int64_t)GetLastError();goto done;}
    attributes=1;
    if(!UpdateProcThreadAttribute(start.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                  inherited,sizeof inherited,NULL,NULL)){result=-(int64_t)GetLastError();goto done;}
    start.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    start.StartupInfo.hStdInput=inherited[0];start.StartupInfo.hStdOutput=inherited[1];start.StartupInfo.hStdError=inherited[2];
    job=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;memset(&limits,0,sizeof limits);
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!job||!SetInformationJobObject(job,JobObjectExtendedLimitInformation,&limits,sizeof limits)){result=-(int64_t)GetLastError();goto done;}
    InterlockedExchange(&meow_interrupted,0);
    if(!SetConsoleCtrlHandler(meow_interrupt,TRUE)){result=-(int64_t)GetLastError();goto done;}
    handler=1;
    if(!CreateProcessW(exe,command,NULL,NULL,TRUE,CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT|CREATE_UNICODE_ENVIRONMENT,
                       env_block,dir,&start.StartupInfo,&child)){result=-(int64_t)GetLastError();goto done;}
    if(!AssignProcessToJobObject(job,child.hProcess)||ResumeThread(child.hThread)==(DWORD)-1){result=-(int64_t)GetLastError();goto done;}
    for(;;){
        DWORD waited=WaitForSingleObject(child.hProcess,50);
        if(waited==WAIT_OBJECT_0){DWORD code;if(!GetExitCodeProcess(child.hProcess,&code))result=-(int64_t)GetLastError();else result=code;break;}
        if(waited==WAIT_FAILED){result=-(int64_t)GetLastError();break;}
        if(InterlockedCompareExchange(&meow_interrupted,0,0)){result=130;break;}
    }
done:
    if(child.hProcess){
        if(result<0||result==130){if(job)TerminateJobObject(job,130);TerminateProcess(child.hProcess,130);}
        if(job){CloseHandle(job);job=NULL;}
        if(WaitForSingleObject(child.hProcess,5000)!=WAIT_OBJECT_0&&result>=0)result=-ERROR_TIMEOUT;
        CloseHandle(child.hProcess);
    }
    if(child.hThread)CloseHandle(child.hThread);
    if(handler&&!SetConsoleCtrlHandler(meow_interrupt,FALSE)&&result>=0)result=-(int64_t)GetLastError();
    if(job)CloseHandle(job);
    if(attributes)DeleteProcThreadAttributeList(start.lpAttributeList);
    free(start.lpAttributeList);
    for(int i=0;i<3;i++)if(inherited[i])CloseHandle(inherited[i]);
    free(command);free(dir);free(exe);
    free(env_entries);free(env_words);free(env_block);
#else
    struct sigaction old_int,old_term,old_ttou,old_pipe;
    meow_interrupted=0;
    if(sigaction(SIGINT,NULL,&old_int)||signal(SIGINT,meow_interrupt)==SIG_ERR){result=-errno;goto done;}
    if(sigaction(SIGTERM,NULL,&old_term)||signal(SIGTERM,meow_interrupt)==SIG_ERR){result=-errno;sigaction(SIGINT,&old_int,NULL);goto done;}
    if(sigaction(SIGTTOU,NULL,&old_ttou)||signal(SIGTTOU,SIG_IGN)==SIG_ERR){result=-errno;sigaction(SIGTERM,&old_term,NULL);sigaction(SIGINT,&old_int,NULL);goto done;}
    if(sigaction(SIGPIPE,NULL,&old_pipe)||signal(SIGPIPE,SIG_IGN)==SIG_ERR){result=-errno;sigaction(SIGTTOU,&old_ttou,NULL);sigaction(SIGTERM,&old_term,NULL);sigaction(SIGINT,&old_int,NULL);goto done;}
    pid_t foreground=isatty(STDIN_FILENO)?tcgetpgrp(STDIN_FILENO):-1;
    if(foreground!=getpgrp())foreground=-1;
    int gate[2];
    if(pipe(gate)){result=-errno;goto restore_signals;}
    if(fcntl(gate[0],F_SETFD,FD_CLOEXEC)||fcntl(gate[1],F_SETFD,FD_CLOEXEC)){
        result=-errno;close(gate[0]);close(gate[1]);goto restore_signals;
    }
    pid_t child=fork();
    if(child==0){
        close(gate[1]);
        sigaction(SIGINT,&old_int,NULL);sigaction(SIGTERM,&old_term,NULL);sigaction(SIGTTOU,&old_ttou,NULL);sigaction(SIGPIPE,&old_pipe,NULL);
        if(setpgid(0,0)||chdir(cwd)){perror("meow child setup");_exit(126);}
        char ready;ssize_t received;
        do { received=read(gate[0],&ready,1); } while(received<0&&errno==EINTR);
        close(gate[0]);if(received!=1)_exit(126);
        if(environment)execve(args[0],args,environment);else execv(args[0],args);
        perror("meow exec");_exit(127);
    }
    close(gate[0]);
    if(child<0){result=-errno;close(gate[1]);}
    else {
        int status=0;
        if(setpgid(child,child)&&errno!=EACCES&&errno!=ESRCH)result=-errno;
        if(foreground>=0&&tcsetpgrp(STDIN_FILENO,child))result=-errno;
        if(result>=0&&write(gate[1],"x",1)!=1)result=-errno;
        close(gate[1]);
        for(;;){
            /* A background invocation must not take the shell's terminal.
               Hand it over only after the shell foregrounds this job. */
            if(foreground<0&&isatty(STDIN_FILENO)&&tcgetpgrp(STDIN_FILENO)==getpgrp()){
                foreground=getpgrp();
                if(tcsetpgrp(STDIN_FILENO,child))result=-errno;
                else kill(-child,SIGCONT);
            }
            if(result<0||meow_interrupted)kill(-child,SIGKILL);
            pid_t waited=waitpid(child,&status,WNOHANG);
            if(waited==child){if(result>=0)result=meow_interrupted?128+meow_interrupted:WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status);break;}
            if(waited<0&&errno!=EINTR){result=-errno;break;}
            struct timespec delay={0,10000000};nanosleep(&delay,NULL);
        }
        kill(-child,SIGKILL);
        if(foreground>=0&&tcsetpgrp(STDIN_FILENO,foreground)&&result>=0)result=-errno;
    }
restore_signals:
    if(sigaction(SIGPIPE,&old_pipe,NULL)&&result>=0)result=-errno;
    if(sigaction(SIGTTOU,&old_ttou,NULL)&&result>=0)result=-errno;
    if(sigaction(SIGTERM,&old_term,NULL)&&result>=0)result=-errno;
    if(sigaction(SIGINT,&old_int,NULL)&&result>=0)result=-errno;
done:;
#endif
    free(environment);free(args);return result;
}
static int64_t meowRunInherited(const void *raw,int64_t size,int64_t count){return meowRunConfigured(raw,size,count,NULL,0,-1);}
#endif
