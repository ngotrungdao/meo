#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
#endif

__attribute__((objc_subclassing_restricted))
@interface DemoTicket : NSObject {
    @public long _value;
    DemoTicket *_peer;
}
+ (DemoTicket * _Nullable)newTicket:(long)value;
- (instancetype _Nullable)initWithNumber:(long)value;
- (DemoTicket * _Nullable)copyTicket;
- (DemoTicket * _Nonnull)alias __attribute__((ns_returns_not_retained));
+ (DemoTicket * _Nullable)temporary:(long)value __attribute__((ns_returns_autoreleased));
+ (int)accept:(DemoTicket * _Nonnull __attribute__((ns_consumed)))ticket;
- (const unsigned char * _Nullable)bytes;
- (unsigned long)length;
- (long)value;
- (void)setValue:(long)value;
- (int)linkCycle;
- (int)unlinkCycle;
@end

__attribute__((objc_subclassing_restricted))
@interface UnknownTicket : NSObject
- (UnknownTicket * _Nullable)unclassified;
- (UnknownTicket * _Nullable)copyInvalid __attribute__((ns_returns_not_retained));
- (UnknownTicket * _Nullable)newspaper;
- (UnknownTicket * _Nullable)other __attribute__((objc_method_family(copy)));
@end
