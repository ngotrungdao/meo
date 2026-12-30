#pragma once
#include "widget.h"
@interface DemoButton (ReviewOnly) <ButtonListener>
- (void)adopt:(id _Nonnull __attribute__((ns_consumed)))item;
- (id _Nullable)token __attribute__((ns_returns_retained));
- (int)obsolete __attribute__((unavailable("obsolete")));
- (int)later __attribute__((availability(macos,introduced=15.0)));
- (int)total:(int)value, ...;
- (int)while;
+ (int)while;
- (long long)add:(int)x with:(long long)y;
- (void)observe:(void (^ _Nonnull)(NSInteger))block;
@end
@class DeferredButton;
