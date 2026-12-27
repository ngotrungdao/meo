#import <Foundation/Foundation.h>
#import "ticket.h"
#include "audit.h"

@implementation DemoTicket
+ (instancetype)alloc {
    DemoTicket *ticket = [super alloc];
    if (ticket) ++made;
    return ticket;
}
- (void)dealloc {
    ++destroyed;
    [super dealloc];
}
+ (DemoTicket *)newTicket:(long)value {
    if (value == -1 || fault_at("create")) return nil;
    if (value == -3) @throw @"factory";
    return [[self alloc] initWithNumber:value];
}
- (instancetype)initWithNumber:(long)value {
    self = [super init];
    if (!self) return nil;
    if (value == -1 || fault_at("init")) {
        [self release];
        return nil;
    }
    if (value == -2) {
        [self release];
        return [DemoTicket newTicket:42];
    }
    if (value == -3) {
        [self release];
        @throw @"initializer";
    }
    _value = value;
    return self;
}
- (DemoTicket *)copyTicket {
    if (_value == 55) return [self retain];
    return [DemoTicket newTicket:_value];
}
- (DemoTicket *)alias { return self; }
+ (DemoTicket *)temporary:(long)value {
    @autoreleasepool {
        [[self newTicket:0] autorelease];
    }
    ++nested;
    return [[self newTicket:value] autorelease];
}
+ (int)accept:(DemoTicket *)ticket {
    long value = ticket->_value;
    [ticket release];
    if (value == 13) @throw @"consumed";
    return value == 9 ? -9 : 0;
}
- (const unsigned char *)bytes {
    if (!_value || _value == 66) return NULL;
    const unsigned char data[] = {65, 0, 90};
    return [[NSData dataWithBytes:data length:sizeof data] bytes];
}
- (unsigned long)length { return _value == 99 ? ~0UL : _value ? 3 : 0; }
- (long)value { return _value; }
- (void)setValue:(long)value { _value = value; }
- (int)linkCycle { if (!_peer) _peer = [self retain]; return 1; }
- (int)unlinkCycle {
    DemoTicket *old = _peer;
    _peer = nil;
    [old release];
    return 0;
}
@end
