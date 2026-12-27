#import <Foundation/Foundation.h>
#import "source.h"
#include "backend.h"

@implementation Feed
+ (int)reply:(int (^)(long))block { return block(6); }
+ (instancetype)begin:(Notice)b once:(BOOL)once __attribute__((ns_returns_retained)) {
    Feed *f = [Feed new];
    if (!f) return nil;
    COUNT(16);
    f->_handler = KEEP(b);
    if (!f->_handler) { [f release]; return nil; }
    COUNT(9);
    if (!admit(f->_handler, once)) { [f release]; return nil; }
    if (once) { DROP(f->_handler); COUNT(10); f->_handler = nil; }
    return f;
}
+ (instancetype)newOnce:(Notice)b { return [self begin:b once:YES]; }
+ (instancetype)newFeed:(Notice)b { return [self begin:b once:NO]; }
- (void)invalidate {
    if (!ENTRY()) abort();
#ifdef BF_TEST
    if (_handler && CALL(_handler, 99) != 2) abort();
    if (_handler) COUNT(13);
#endif
}
- (void)dealloc {
    if (_handler) { DROP(_handler); COUNT(10); _handler = nil; }
    retire(nil);
    [super dealloc];
}
@end
