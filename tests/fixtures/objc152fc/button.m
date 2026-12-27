#import "widget.h"
#include "support.h"
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>

static int sessions, objects;
@implementation DemoButton
+ (int)defaultValue { return 21; }
- (long long)add:(int)x to:(long long)y {
    if ((x > 0 && y > LLONG_MAX - x) || (x < 0 && y < LLONG_MIN - x))
        @throw self;
    return x + y;
}
- (BOOL)matchesNumber:(NSInteger)n { return _value == n; }
- (double)scale:(float)x by:(double)y { return x * y; }
- (void)dealloc {
    --objects;
    [super dealloc];
}
@end

typedef struct { DemoButton *item; } Session;
void button_close(void *handle) {
    Session *s = handle;
    if (s && pthread_main_np()) {
        [s->item release];
        --sessions;
        free(s);
    }
}
void *button_open(int fail) {
    if (!pthread_main_np() || fail == 1)
        return NULL;
    Session *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    ++sessions;
    @autoreleasepool {
        @try {
            s->item = [DemoButton new];
            if (s->item) {
                ++objects;
                s->item.value = 21;
                if (!fail)
                    return s;
            }
        } @catch (...) {
            /* The session owns every completed acquisition. */
        }
    }
    button_close(s);
    return NULL;
}

void *mb_borrow_DemoButton(void *handle) { return ((Session *)handle)->item; }
int button_live(void) { return pthread_main_np() ? (sessions != 0 || objects != 0) : -1; }
