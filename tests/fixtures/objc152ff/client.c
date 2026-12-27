#include "bindings.h"
#include <assert.h>
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HANDLE entered, resume;
#define SIGNAL(x) assert(SetEvent(x))
#define WAIT(x) assert(WaitForSingleObject(x, 8000) == WAIT_OBJECT_0)
#else
#include <pthread.h>
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static int entered, resume;
#define SIGNAL(x) do { pthread_mutex_lock(&mu); x = 1; pthread_cond_signal(&cond); pthread_mutex_unlock(&mu); } while (0)
#define WAIT(x) do { pthread_mutex_lock(&mu); while (!x) pthread_cond_wait(&cond, &mu); pthread_mutex_unlock(&mu); } while (0)
#endif

static int phase, posts, acks;
static int post(void *ctx, int64_t value) {
    assert(ctx == &phase);
    if (value == 19) {
        assert(!bf_affine());
        SIGNAL(entered);
        WAIT(resume);
        assert(phase == 2);
        phase = 3;
        return 2;
    }
    ++posts;
    return value == 5;
}
static void done(void *ctx) {
    assert(ctx == &phase && phase != 2);
    acks++;
}
static void *start(int mode) {
    bf_mode(mode);
    return mb_Feed_c_newFeed_(post, &phase, done);
}
#ifdef _WIN32
static DWORD WINAPI held(void *ignored)
#else
static void *held(void *ignored)
#endif
{
    (void)ignored;
    assert(!bf_affine() && !mb_Feed_c_newFeed_(post, &phase, done));
    assert(mb_Feed_c_reply_().status == -5);
    assert(bf_late(1) == 2);
    return 0;
}

int main(void) {
    assert(bf_affine() && mb_Feed_c_reply_().integer == 42);
    assert(!start(1) && !start(2) && !start(3) && !start(7));
    assert(posts == 1 && !acks && !bf_count(5));
    void *p = start(4); /* cancel before submission */
    assert(p);
    mb_Feed_c_newFeed__stop(p);
    assert(acks == 1);
    bf_mode(0);
    p = mb_Feed_c_newOnce_(post, &phase, done);
    assert(p && posts == 2);
    mb_Feed_c_newOnce__stop(p);
    assert(acks == 2);
    p = start(8);
    assert(p && bf_count(14) == 1);
    mb_Feed_c_newFeed__stop(p);
    assert(acks == 3);
    p = start(5);
    assert(p);
#ifdef _WIN32
    entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    resume = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE thread = CreateThread(NULL, 0, held, NULL, 0, NULL);
    assert(thread && entered && resume);
#else
    pthread_t thread;
    assert(!pthread_create(&thread, NULL, held, NULL));
#endif
    WAIT(entered);
    phase = 2;
    mb_Feed_c_newFeed__stop(p);
    assert(acks == 3 && bf_count(0) == bf_count(1)+1);
    SIGNAL(resume);
#ifdef _WIN32
    WAIT(thread);
    assert(CloseHandle(thread) && CloseHandle(entered) && CloseHandle(resume));
#else
    assert(!pthread_join(thread, NULL));
#endif
    assert(phase == 3 && acks == 4);
    p = start(6);
    assert(p);
    mb_Feed_c_newFeed__stop(p);
    void *replacement = start(4);
    assert(replacement && bf_late(1) == 2 && acks == 5);
    mb_Feed_c_newFeed__stop(replacement);
    assert(acks == 6 && bf_count(6)==6 && bf_count(4)==6 && bf_count(5)==6);
    assert(bf_count(0)==bf_count(1) && bf_count(2)==bf_count(3) && bf_count(9)==bf_count(10));
    assert(bf_count(16)==bf_count(17) && bf_count(7)==bf_count(8));
    for (int i=0;i<18;i++) printf("%d ",bf_count(i));
    puts("");
    return 0;
}
