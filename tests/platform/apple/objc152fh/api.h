#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
#endif
__attribute__((objc_subclassing_restricted))
@interface TransferJob : NSObject {
    id _Nullable _gate;
}
+ (long)foundation;
+ (long)appkit;
+ (instancetype _Nullable)newCopy:(int (^ _Nonnull)(long))result;
+ (instancetype _Nullable)newHeld:(int (^ _Nonnull)(long))result;
- (void)invalidate;
@end
