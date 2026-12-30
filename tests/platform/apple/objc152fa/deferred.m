/* Signature probes only. This unit is never linked or invoked. */
#import "reference.h"
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>

void ref_delegate(id<MEOListener> listener, NSInteger value) {
    [listener badgeChanged:value];
}
void ref_block(MEOReference *b, void (^handler)(NSInteger)) {
    [b observe:handler];
}
BOOL ref_appkit(NSControl *c) { return [c isEnabled]; }
id<MTLBuffer> ref_metal(id<MTLDevice> device, NSUInteger count, MTLResourceOptions options) {
    return [device newBufferWithLength:count options:options];
}
