#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#include "vectors.h"
#include <assert.h>
#include <stdio.h>
#include <pthread.h>
static int order;
@interface RefAction : NSObject
- (void)hit:(id)sender;
@end
@implementation RefAction
- (void)hit:(NSButton *)sender { assert(sender.enabled && !sender.window); order = order*10+2; }
- (void)dealloc { order = order*10+4; [super dealloc]; }
@end
int main(void) {
    @autoreleasepool {
        NSData *a = [NSData dataWithBytes:input length:sizeof input];
        NSString *s = [[[NSString alloc] initWithBytes:a.bytes length:a.length encoding:NSUTF8StringEncoding] autorelease];
        NSData *back = [s dataUsingEncoding:NSUTF8StringEncoding];
        assert([@"Meo" length] == 3 && s.length == 5 && [back isEqualToData:a]);
        assert(![[[NSString alloc] initWithBytes:invalid length:1 encoding:NSUTF8StringEncoding] autorelease]);
        assert([[@"" dataUsingEncoding:NSUTF8StringEncoding] length] == 0);
        printf("foundation=%lld\n", (long long)digest_bytes(back.bytes, back.length));
        assert(pthread_main_np());
        [NSApplication sharedApplication];
        @autoreleasepool {
            NSButton *b = [[NSButton alloc] initWithFrame:NSMakeRect(0,0,20,20)];
            RefAction *r = [RefAction new];
            [b setEnabled:NO];
            assert(!b.enabled);
            order = 1;
            [b setTarget:r]; [b setAction:@selector(hit:)];
            [b setEnabled:YES];
            assert([NSApp sendAction:b.action to:b.target from:b]);
            [b setAction:NULL]; [b setTarget:nil];
            order = order*10+3;
            [r release]; [b release];
        }
        printf("appkit=%d\n", order);
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { puts("device=absent"); return 0; }
        printf("device=%s\n", d.name.UTF8String);
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLBuffer> src = [d newBufferWithBytes:input length:sizeof input options:MTLResourceStorageModeShared];
        id<MTLBuffer> dst = [d newBufferWithLength:sizeof input options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> cmd = [q commandBuffer];
        id<MTLBlitCommandEncoder> enc = [cmd blitCommandEncoder];
        assert(enc && src && dst);
        [enc copyFromBuffer:src sourceOffset:0 toBuffer:dst destinationOffset:0 size:sizeof input];
        [enc endEncoding]; [cmd commit]; [cmd waitUntilCompleted];
        assert(cmd.status == MTLCommandBufferStatusCompleted);
        printf("metal=%lld\n", (long long)digest_bytes(dst.contents, dst.length));
        [src release]; [dst release]; [q release]; [d release];
    }
}
