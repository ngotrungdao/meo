#pragma once
#include <profile.h>
#if MEO_LEVEL != 7 || MEO_TWEAK != 3
#error wrong include order or macro set
#endif
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
typedef _Bool BOOL;
#endif
typedef long NSInteger;
@protocol ButtonListener
- (void)didChange:(NSInteger)value;
@end

__attribute__((objc_subclassing_restricted))
@interface DemoButton : NSObject
+ (int)defaultValue;
@property(nonatomic) NSInteger value;
- (long long)add:(int)x to:(long long)y;
- (BOOL)matchesNumber:(NSInteger)n;
- (double)scale:(float)x by:(double)y;
@end
