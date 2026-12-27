#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
#endif
__attribute__((objc_subclassing_restricted))
@interface Desk : NSObject
+ (instancetype _Nullable)newWindow:(long)mode;
+ (long)live;
- (long)draw;
- (long)poll;
- (long)ticket;
- (void)perform:(long)operation;
@end
