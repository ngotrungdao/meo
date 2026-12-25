/* Fail the first console start. Count successful starts across streams. */
#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include <string.h>
static int starts;
#ifdef _WIN32
#include <windows.h>
#define CreateThread(a,b,fn,d,e,f) (!strcmp(#fn, "meo_console_run") && ++starts == 1 ? \
    (SetLastError(ERROR_NOT_ENOUGH_MEMORY), (HANDLE)NULL) : CreateThread(a,b,fn,d,e,f))
#else
#include <pthread.h>
#include <errno.h>
#define pthread_create(a,b,fn,d) (!strcmp(#fn, "meo_console_run") && ++starts == 1 ? \
    EAGAIN : pthread_create(a,b,fn,d))
#endif
#define main sample_main
#include "program.c"
#undef main

int main(void) {
    int status = sample_main();
    return status || starts != 2 || meo_console_count || meo_console_closing || meo_line.bytes;
}
