/* Author-only implementation. Compile with ARC and ARC exception cleanup. */
#import <Foundation/Foundation.h>
#include "badge_internal.h"

__attribute__((visibility("hidden")))
@interface MeoSampleBadge : NSObject {
@public
    NSData *label;
    void (^observer)(int);
}
@end

@implementation MeoSampleBadge
- (void)dealloc {
    ++badge_counts[BADGE_DEALLOC];
}
@end

int payload_init(Badge *b, const void *bytes, int fault) {
    @autoreleasepool {
        @try {
            MeoSampleBadge *item = [MeoSampleBadge new];
            if (!item)
                return BADGE_MEMORY;
            ++badge_counts[BADGE_OBJECT];
            /* Transfer before the next fallible operation. The caller's
               rollback owns this retain even if copying the label fails. */
            b->payload = (__bridge_retained void *)item;
            if (fault == 2)
                return BADGE_MEMORY;
            item->label = [NSData dataWithBytes:bytes length:b->length];
            if (!item->label)
                return BADGE_MEMORY;
            b->bytes = item->label.bytes;
            return 0;
        } @catch (...) {
            return BADGE_EXCEPTION;
        }
    }
}

int payload_subscribe(Badge *b, int fault) {
    @autoreleasepool {
        @try {
            if (fault == 3)
                return BADGE_REGISTRATION;
            MeoSampleBadge *item = (__bridge MeoSampleBadge *)b->payload;
            /* Only a native, non-owning pointer is captured. The block
               never escapes this object and cannot retain its owner. */
            item->observer = ^(int value) { b->value = value; };
            if (fault == 4)
                @throw [NSException exceptionWithName:@"BadgeRegistration"
                                               reason:@"injected after subscription" userInfo:nil];
            return 0;
        } @catch (...) {
            return BADGE_EXCEPTION;
        }
    }
}

int payload_deliver(Badge *b, int value) {
    @autoreleasepool {
        @try {
            MeoSampleBadge *item = (__bridge MeoSampleBadge *)b->payload;
            item->observer(value);
            return 0;
        } @catch (...) {
            return BADGE_EXCEPTION;
        }
    }
}

/* No user callbacks, dispatch, new pool or fallible work during teardown.
   The only destructors release immutable bytes and the private block. */
void payload_detach(Badge *b) {
    MeoSampleBadge *item = (__bridge MeoSampleBadge *)b->payload;
    item->observer = nil;
}
void payload_release(Badge *b) {
    MeoSampleBadge *item = (__bridge_transfer MeoSampleBadge *)b->payload;
    b->payload = NULL;
    (void)item;
}
