#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
#endif
__attribute__((objc_subclassing_restricted))
@interface Feed : NSObject {
    int (^_Nullable _handler)(long);
}
+ (int)reply:(int (^ _Nonnull)(long))block;
+ (instancetype _Nullable)newOnce:(int (^ _Nonnull)(long))block;
+ (instancetype _Nullable)newFeed:(int (^ _Nonnull)(long))block;
- (void)invalidate;
@end
