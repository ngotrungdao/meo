#include "bindings.h"
#include <assert.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static DWORD WINAPI wrong(void *arg)
#else
#include <pthread.h>
static void *wrong(void *arg)
#endif
{
    struct MbOwner_Desk *nothing = NULL;
    assert(mb_Desk_c_newWindow_(0,&nothing)==-5 && !nothing);
    assert(mb_Desk_i_draw(arg).status==-5);
    assert(mb_Desk_i_poll(arg).status==-5);
    return 0;
}
#define EXPECT(op, value) do { \
    struct MbAnswer a = (op); \
    if (a.status || a.integer != (value)) { \
        fprintf(stderr, "%s status=%d value=%lld expected=%d\n", #op, a.status, (long long)a.integer, (value)); \
        mb_release_Desk(owner); \
        return 1; \
    } \
} while (0)

int main(void) {
    struct MbOwner_Desk *owner = NULL;
    for (int mode=10; mode<=14; mode++) {
        assert(!mb_Desk_c_newWindow_(mode,&owner) && !owner);
        assert(mb_Desk_c_live().integer==0);
    }
    assert(!mb_Desk_c_newWindow_(0,&owner) && owner);
#ifdef _WIN32
    HANDLE child = CreateThread(NULL,0,wrong,owner,0,NULL);
    assert(child && WaitForSingleObject(child,8000)==WAIT_OBJECT_0 && CloseHandle(child));
#else
    pthread_t child;
    assert(!pthread_create(&child,NULL,wrong,owner) && !pthread_join(child,NULL));
#endif
    EXPECT(mb_Desk_i_draw(owner),4);
    for (int i=1; i<=3; i++) assert(!mb_Desk_i_perform_(owner,i).status);
    EXPECT(mb_Desk_i_poll(owner),1);
    EXPECT(mb_Desk_i_poll(owner),65);
    EXPECT(mb_Desk_i_poll(owner),3);
    EXPECT(mb_Desk_i_draw(owner),5);
    mb_Desk_i_perform_(owner,4);
    mb_Desk_i_perform_(owner,6);
    assert(mb_Desk_i_draw(owner).integer==-2 && mb_Desk_i_poll(owner).integer==-2);
    assert(!mb_release_Desk(owner) && mb_Desk_c_live().integer==0);
    puts("4 1 65 3 5 -2 0");
}
