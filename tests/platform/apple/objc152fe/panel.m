#import <Foundation/Foundation.h>
#import "panel.h"
#include "ledger.h"
#include "delegates.h"

static id<MEOListener> pending;
static int queued_slot;

@implementation PanelBase
@synthesize value = _value;
- (instancetype)init {
    self = [super init];
    if (self) counts[MADE]++;
    return self;
}
- (void)dealloc {
    if (_occupied) abort();
    counts[DESTROYED]++;
    [super dealloc];
}
- (long)score { return _value; }
- (int)subscribe:(id<MEOListener>)listener {
    counts[ATTEMPTS]++;
    [listener badgeChanged:-1]; /* inactive during prepare */
    if (fail == 3) { fail = 0; return 31; }
    if (fail == 5) { fail = 0; @throw @"before publication"; }
    int i = (_occupied & 1) ? 1 : 0;
    if (_occupied == 3) return 32;
    if (!_occupied) _oldest = i;
    _occupied |= 1 << i;
    if (pending && i == queued_slot) counts[REUSED]++;
    if (_strong) { [(id)listener retain]; counts[PROVIDER_REFS]++; }
    _slots[i] = listener;
    counts[OBSERVERS]++;
    return 0;
}
- (void)unsubscribe:(id<MEOListener>)listener {
    /* Always retire the oldest subscription. Avoid an autoreleasing weak
       load during mandatory teardown. Delivery alone loads the weak slot. */
    if (!_occupied) abort();
    _slots[_oldest] = nil;
    _occupied &= ~(1 << _oldest);
    _oldest ^= 1;
    counts[OBSERVERS]--;
    counts[DETACHED]++;
    [listener badgeChanged:-2]; /* already revoked */
    if (_strong) { counts[PROVIDER_REFS]--; [(id)listener release]; }
}
- (int)emit {
    id<MEOListener> listener = _slots[_oldest];
    if (!listener) return -30;
    [listener badgeChanged:_value];
    if ([(id)listener respondsToSelector:@selector(approval)]) {
        counts[PRESENT]++;
        return [listener approval];
    }
    counts[ABSENT]++;
    return -20;
}
- (int)deferEvent {
    if (pending || !_occupied) return -1;
    queued_slot = _oldest;
    pending = [(id)_slots[queued_slot] retain];
    counts[QUEUED]++;
    return 0;
}
@end

@implementation WeakPanel
+ (instancetype)newWithValue:(long)n {
    WeakPanel *p = [[self alloc] init];
    p.value = n;
    return p;
}
- (long)score { return [super score] == 7 ? 17 : [super score]; }
- (int)install:(id<MEOListener>)listener { return [self subscribe:listener]; }
- (void)remove:(id<MEOListener>)listener { [self unsubscribe:listener]; }
@end

@implementation StrongPanel
+ (instancetype)newWithValue:(long)n {
    StrongPanel *p = [[self alloc] init];
    if (p) { p->_strong = 1; p.value = n; }
    return p;
}
- (int)install:(id<MEOListener>)listener { return [self subscribe:listener]; }
- (void)remove:(id<MEOListener>)listener { [self unsubscribe:listener]; }
@end

int panel_late(void) {
    if (!pending) return -1;
    int before = counts[DELIVERED];
    [pending badgeChanged:-3];
    [(id)pending release];
    pending = nil;
    counts[QUEUED]--;
    return counts[DELIVERED] - before;
}

/* Independent implementation of the listener and direct native calls. */
@interface ReferenceObserver : NSObject <MEOListener> {
    @public int live;
}
@end
@implementation ReferenceObserver
- (void)badgeChanged:(long)value {
    if (live && value != 7) abort();
    counts[live ? DELIVERED : SUPPRESSED]++;
}
- (void)dealloc { counts[RELEASED]++; [super dealloc]; }
@end
@interface FullObserver : ReferenceObserver
@end
@implementation FullObserver
- (int)approval { return 42; }
@end

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wprotocol"
@interface MissingObserver : NSObject <MEOListener>
@end
@implementation MissingObserver
@end
#pragma clang diagnostic pop
int panel_validate(void) {
    @autoreleasepool {
        NSObject *probe = [NSObject new];
        __weak NSObject *weak = probe;
        [probe release];
        if (weak) return 5;
        Protocol *p = @protocol(MEOListener);
        SEL n = @selector(badgeChanged:), r = @selector(approval);
        int status_list[] = {
            mb_check_listener([MissingObserver class], p, n, r, 0),
            mb_check_listener([NSObject class], p, n, r, 0),
            mb_check_listener([ReferenceObserver class], p, n, r, 0),
            mb_check_listener([ReferenceObserver class], p, n, r, 1),
            mb_check_listener([FullObserver class], p, n, r, 1)
        };
        int expected[] = {MD_MISSING, MD_RECEIVER, MD_OK, MD_MISSING, MD_OK};
        for (int i = 0; i < 5; ++i) {
            if (status_list[i] != expected[i]) {
                fprintf(stderr, "protocol case %d returned %d, expected %d\n", i, status_list[i], expected[i]);
                return 1;
            }
        }
        MDEntry entry;
        MDRequest req = {"score", MD_INSTANCE, MD_LONG, MD_FIXED_SCALAR};
        MDOutput answer = {0};
        if (mb_bind_inherited(&entry, "WeakPanel", "PanelBase", req)) return 2;
        NSObject *wrong = [[NSObject alloc] init];
        int status = md_send(&entry, wrong, (MDInput){.shape=MD_LONG}, &answer);
        [wrong release];
        if (status != MD_RECEIVER) return 3;
        req.shape = MD_INT;
        if (mb_bind_inherited(&entry, "WeakPanel", "PanelBase", req) != MD_SIGNATURE) return 4;
        return counts[ATTEMPTS] != 0;
    }
}

int panel_reference(void) {
    @autoreleasepool {
        for (int strong = 0; strong < 2; ++strong) {
            PanelBase *p = strong ? (PanelBase *)[StrongPanel newWithValue:3] : [WeakPanel newWithValue:3];
            p.value = 7;
            if (p.value != 7 || [p score] != (strong ? 7 : 17)) abort();
            ReferenceObserver *old = nil;
            for (int step = 0; step < 3; ++step) {
                ReferenceObserver *next = strong ? [FullObserver new] : [ReferenceObserver new];
                counts[CREATED]++;
                if ([p subscribe:next]) abort();
                if (old) { old->live = 0; [p unsubscribe:old]; [old release]; }
                old = next;
                old->live = 1;
                if ([p emit] != (strong ? 42 : -20)) abort();
                if (!step && [p deferEvent]) abort();
            }
            old->live = 0;
            [p unsubscribe:old];
            [old release];
            [p release];
            if (panel_late()) abort();
        }
    }
    return 0;
}
