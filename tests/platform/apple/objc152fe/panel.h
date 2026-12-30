#pragma once
#if __has_include(<objc/NSObject.h>)
#import <objc/NSObject.h>
#else
__attribute__((objc_root_class))
@interface NSObject
@end
#endif

@protocol MEOListener
- (void)badgeChanged:(long)value;
@optional
- (int)approval;
@end

@interface PanelBase : NSObject {
    long _value;
    __weak id<MEOListener> _slots[2];
    int _occupied, _oldest;
    int _strong;
}
@property(nonatomic) long value;
- (long)score;
- (int)emit;
- (int)deferEvent;
@end

__attribute__((objc_subclassing_restricted))
@interface WeakPanel : PanelBase
+ (instancetype _Nullable)newWithValue:(long)value;
- (long)score;
- (int)install:(id<MEOListener> _Nonnull)listener;
- (void)remove:(id<MEOListener> _Nonnull)listener;
@end

__attribute__((objc_subclassing_restricted))
@interface StrongPanel : PanelBase
+ (instancetype _Nullable)newWithValue:(long)value;
- (int)install:(id<MEOListener> _Nonnull)listener;
- (void)remove:(id<MEOListener> _Nonnull)listener;
@end
