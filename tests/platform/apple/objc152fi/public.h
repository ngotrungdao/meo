#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
typedef _Bool BOOL;
#endif
typedef long NSInteger;
__attribute__((objc_subclassing_restricted))
@interface MEOReference : NSObject
+ (instancetype _Nullable)newWithValue:(NSInteger)value;
+ (int)defaultValue;
@property(nonatomic) NSInteger value;
- (long long)add:(int)x to:(long long)y;
- (BOOL)matchesNumber:(NSInteger)number;
- (double)scale:(float)x by:(double)y;
- (int)firstByte:(const unsigned char * _Nullable)data;
- (MEOReference * _Nullable)maybe:(BOOL)present __attribute__((ns_returns_not_retained));
- (MEOReference * _Nullable)copy;
@end
