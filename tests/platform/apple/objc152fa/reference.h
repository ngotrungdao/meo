/* Private oracle, not a package API. Compile for the actual Mac target. */
#import <Foundation/Foundation.h>
#include "types.h"

NS_ASSUME_NONNULL_BEGIN
__attribute__((objc_subclassing_restricted))
@interface MEOReference : NSObject
+ (nullable instancetype)newWithValue:(NSInteger)value;
+ (int)defaultValue;
@property(nonatomic) NSInteger value;
- (long long)add:(int)x to:(long long)y;
- (BOOL)matchesNumber:(NSInteger)number;
- (double)scale:(float)x by:(double)y;
- (int)firstByte:(const unsigned char * _Nullable)data;
- (nullable MEOReference *)maybe:(BOOL)present;
- (nullable id)copy;
- (int)checkedValue:(BOOL)shouldThrow;
- (MEOPoint)point;
- (MEORange)range;
@end

/* Declare rejected and future cases separately. They have no implementation. */
@interface MEOReference (ReviewOnly)
- (int)retired NS_UNAVAILABLE;
- (int)total:(int)first, ...;
- (void)take:(id __attribute__((ns_consumed)))value;
- (void)observe:(void (^)(NSInteger))handler;
@end
@protocol MEOListener <NSObject>
- (void)badgeChanged:(NSInteger)value;
@end
NS_ASSUME_NONNULL_END
