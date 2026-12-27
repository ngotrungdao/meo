#import <Foundation/Foundation.h>
#include "bindings.h"
#include <assert.h>
#include <dispatch/dispatch.h>
#include <stdio.h>
#include <stdatomic.h>
extern int mf_status(void);
extern void mf_fail_next(void);
static atomic_int posted;
static int post(void *ctx, int64_t v) { assert(ctx && v == 1120); ++posted; dispatch_semaphore_signal((dispatch_semaphore_t)ctx); return 0; }
static void done(void *s) { dispatch_semaphore_signal((dispatch_semaphore_t)s); }
int main(void) {
    @autoreleasepool {
        struct MbAnswer a = mb_TransferJob_c_foundation(), b = mb_TransferJob_c_appkit();
        assert(!a.status && a.integer == 1120 && !b.status && b.integer == 1234);
        dispatch_semaphore_t gate = dispatch_semaphore_create(0);
        assert(gate);
        mf_fail_next();
        assert(!mb_TransferJob_c_newCopy_(post, gate, done));
        assert(!posted && dispatch_semaphore_wait(gate, DISPATCH_TIME_NOW));
        void *held = mb_TransferJob_c_newHeld_(post, gate, done);
        assert(held && !posted);
        mb_TransferJob_c_newHeld__stop(held);
        assert(!dispatch_semaphore_wait(gate, dispatch_time(DISPATCH_TIME_NOW, 5000000000LL)));
        assert(!posted);
        /* Separate signal from the real post, then stop and wait for final release. */
        void *normal = mb_TransferJob_c_newCopy_(post, gate, done);
        assert(normal);
        assert(!dispatch_semaphore_wait(gate, dispatch_time(DISPATCH_TIME_NOW, 5000000000LL)));
        assert(posted == 1);
        mb_TransferJob_c_newCopy__stop(normal);
        assert(!dispatch_semaphore_wait(gate, dispatch_time(DISPATCH_TIME_NOW, 5000000000LL)));
        dispatch_release(gate);
        assert(!mf_status());
        puts("completed=2 cancelled=1 flights=0 buffers=0");
    }
}
