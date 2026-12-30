/* Framework provider, not part of the C-facing application. */
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import "api.h"
#include <Block.h>
#include <pthread.h>
#include <stdatomic.h>
#include "vectors.h"

static int pools, actions;
@interface PoolMark : NSObject
@end
@implementation PoolMark
- (void)dealloc { ++pools; [super dealloc]; }
@end

@interface ActionTarget : NSObject
- (void)performAction:(NSButton *)sender;
@end
@implementation ActionTarget
- (void)performAction:(NSButton *)sender {
    if (pthread_main_np() && sender.enabled) actions = actions * 10 + 2;
}
- (void)dealloc { actions = actions * 10 + 4; [super dealloc]; }
@end

typedef int (^Result)(long);
typedef struct {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLBuffer> src, dst;
    Result result;
} Flight;

#ifdef MF_AUDIT
static atomic_int flights, buffers, completions, cancelled;
static int fail_buffer;
void mf_fail_next(void) { fail_buffer = 1; }
#define TRACK(x) (x)
#else
#define TRACK(x) ((void)0)
#endif

static void retire_flight(Flight *f) {
    if (f->src) TRACK(--buffers);
    if (f->dst) TRACK(--buffers);
    [f->src release];
    [f->dst release];
    [f->queue release];
    [f->device release];
    TRACK(--flights);
    Result result = f->result;
    free(f);
    if (result) Block_release(result);
}

static void complete(Flight *f, id<MTLCommandBuffer> cmd) {
    @autoreleasepool {
        int64_t value = -1;
        @try {
            if (cmd.status == MTLCommandBufferStatusCompleted)
                value = digest_bytes(f->dst.contents, f->dst.length);
        } @catch (...) { value = -2; }
        int result = f->result(value);
        TRACK(++completions);
        if (result == 2) TRACK(++cancelled);
        retire_flight(f);
    }
}

@implementation TransferJob
+ (long)foundation {
    pools = 0;
    long result = -1;
    @autoreleasepool {
        [[PoolMark new] autorelease];
        if ([@"Meo" length] != 3 || sizeof input > NSIntegerMax) return -1;
        NSMutableData *data = [NSMutableData dataWithBytes:input length:sizeof input];
        NSData *copy = [[data copy] autorelease];
        [data resetBytesInRange:NSMakeRange(0, data.length)];
        NSMutableString *s = [[[NSMutableString alloc] initWithData:copy encoding:NSUTF8StringEncoding] autorelease];
        NSString *independent = [[s copy] autorelease];
        [s appendString:@"!"];
        NSData *encoded = [independent dataUsingEncoding:NSUTF8StringEncoding];
        NSString *bad = [[[NSString alloc] initWithBytes:invalid length:1 encoding:NSUTF8StringEncoding] autorelease];
        NSData *empty = [@"" dataUsingEncoding:NSUTF8StringEncoding];
        if (!bad && empty && !empty.length && independent.length == 5 && s.length == 6 &&
            encoded.length == sizeof input && [encoded isEqualToData:copy])
            result = digest_bytes(encoded.bytes, encoded.length);
    }
    return pools == 1 ? result : -1;
}
+ (long)appkit {
    if (!pthread_main_np()) return -2;
    [NSApplication sharedApplication];
    if (!NSClassFromString(@"NSButton") || [NSButton instancesRespondToSelector:NSSelectorFromString(@"meoMissingSelector")])
        return -3;
    actions = 0;
    @autoreleasepool {
        NSButton *button = nil;
        ActionTarget *target = nil;
        @try {
            button = [[NSButton alloc] initWithFrame:NSMakeRect(0, 0, 20, 20)];
            target = [ActionTarget new];
            button.enabled = NO;
            if (button.window || button.enabled || !target) return -4;
            actions = 1;
            button.enabled = YES;
            button.target = target;
            button.action = @selector(performAction:);
            if (![button sendAction:button.action to:button.target]) return -5;
            button.action = NULL;
            button.target = nil;
            if (!button.target && !button.action) actions = actions * 10 + 3;
        } @finally {
            button.target = nil;
            [button release];
            [target release];
        }
    }
    return actions;
}
+ (instancetype)submit:(Result)result held:(BOOL)held __attribute__((ns_returns_retained)) {
    Flight *f = calloc(1, sizeof *f);
    if (!f) return nil;
    TRACK(++flights);
    TransferJob *job = nil;
    BOOL submitted = NO;
    @try {
        job = [self new];
        f->device = MTLCreateSystemDefaultDevice();
        f->queue = [f->device newCommandQueue];
        f->src = [f->device newBufferWithBytes:input length:sizeof input options:MTLResourceStorageModeShared];
        if (f->src) TRACK(++buffers);
#ifdef MF_AUDIT
        if (fail_buffer) { fail_buffer = 0; return nil; }
#endif
        f->dst = [f->device newBufferWithLength:sizeof input options:MTLResourceStorageModeShared];
        if (f->dst) TRACK(++buffers);
        if (!job || !f->src || !f->dst || !f->queue) return nil;
        if (held) {
            job->_gate = [f->device newSharedEvent];
            if (!job->_gate) return nil;
        }
        id<MTLCommandBuffer> cmd = [f->queue commandBuffer];
        if (held) [cmd encodeWaitForEvent:job->_gate value:1];
        id<MTLBlitCommandEncoder> encoder = [cmd blitCommandEncoder];
        if (!encoder || f->src.length < sizeof input || f->dst.length < sizeof input) return nil;
        [encoder copyFromBuffer:f->src sourceOffset:0 toBuffer:f->dst destinationOffset:0 size:sizeof input];
        [encoder endEncoding];
        f->result = Block_copy(result);
        if (!f->result) return nil;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> finished) { complete(f, finished); }];
        [cmd commit];
        submitted = YES;
        return job;
    } @finally {
        if (!submitted) { retire_flight(f); [job release]; }
    }
}
+ (instancetype)newCopy:(Result)result { return [self submit:result held:NO]; }
+ (instancetype)newHeld:(Result)result { return [self submit:result held:YES]; }
- (void)invalidate { if (_gate) [(id<MTLSharedEvent>)_gate setSignaledValue:1]; }
- (void)dealloc { [_gate release]; [super dealloc]; }
@end

#ifdef MF_AUDIT
int mf_status(void) {
    return flights || buffers || completions != 2 || cancelled != 1;
}
#endif
