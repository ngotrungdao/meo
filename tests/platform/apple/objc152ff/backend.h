/* Native provider. Each escaping operation holds its own copy. */
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include "bindings.h"
#ifdef __OBJC__
#include <Block.h>
#include <pthread.h>
typedef int (^Notice)(long);
#define KEEP(b) Block_copy(b)
#define DROP(b) Block_release(b)
#define CALL(b,n) (b)(n)
#define ENTRY() pthread_main_np()
#else
typedef MbSink *Notice;
#define KEEP(b) mb_keep_sink(b)
#define DROP(b) mb_drop_sink(b)
#define CALL(b,n) mb_deliver(MB_STATE(b),n)
#define ENTRY() MB_THREAD()
#endif
#ifdef BF_TEST
static atomic_int counters[18];
static int mode;
static Notice delayed;
#define COUNT(i) atomic_fetch_add(&counters[i],1)
int bf_count(int i) { return i >= 0 && i < 18 ? atomic_load(&counters[i]) : -1; }
void bf_event(const char *name) {
    const char *keys[] = {"capture_open","capture_close","copy","drop","start","stop","ack","pool_enter","pool_leave"};
    for (int i=0;i<9;i++) if (!strcmp(name, keys[i])) { COUNT(i); return; }
}
void bf_mode(int n) { mode = n; }
int bf_run(void) { const char *s = getenv("MEO_BF"); return s ? atoi(s) : 0; }
int bf_fail(const char *name) {
    return (mode==1 && !strcmp(name,"capture")) || (mode==2 && !strcmp(name,"copy"));
}
int bf_affine(void) { return ENTRY(); }
int bf_late(int fire) {
    if (!delayed) return -1;
    Notice old = delayed;
    delayed = NULL;
    int result = fire ? CALL(old,19) : -1;
    DROP(old);
    COUNT(10);
    return result;
}
#else
#define COUNT(i) ((void)0)
#endif

static int admit(Notice b, int once) {
#ifdef BF_TEST
    if (mode == 3) { COUNT(11); if (CALL(b, -7)) abort(); return 0; }
    if (mode == 4) return 1; /* never submitted */
    if (mode == 5 || mode == 6) {
        if (delayed) abort();
        delayed = KEEP(b);
        COUNT(9);
        if (mode == 5) return 1;
    }
    if (mode == 7) return 0;
    if (mode == 8) {
        if (mb_Feed_c_reply_().status != -5) abort();
        COUNT(14);
    }
#endif
    if (once) {
        int r = CALL(b, 9);
#ifdef BF_TEST
        if (CALL(b, 10) != 2) abort();
        COUNT(13);
#endif
        return r == 0;
    }
    const long values[] = {-7, 2, 3, 4, 5};
    for (int i = 0; i < 5; ++i) {
        int result = CALL(b, values[i]);
        if (i < 4 && result != 0) return 0;
        if (i == 4 && result == 1) COUNT(12);
        if (i == 4 && result != 1) return 0;
    }
    return 1;
}
static void retire(Notice b) {
    if (!ENTRY()) abort();
    if (b) {
#ifdef BF_TEST
        if (CALL(b, 99) != 2) abort();
        COUNT(13);
#endif
        DROP(b);
        COUNT(10);
    }
    COUNT(17);
}
