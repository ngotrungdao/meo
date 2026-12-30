/* Independent Clang message expressions. Manual counting makes the two
   successful +1 results and partial initialization observable. */
#import "reference.h"
#import <objc/runtime.h>
#include <stdio.h>

static int created, destroyed, fail_next;

@implementation MEOReference
+ (instancetype)newWithValue:(NSInteger)value {
    if (fail_next == 2) {
        fail_next = 0;
        return NULL;
    }
    MEOReference *object = [[self alloc] init];
    if (!object)
        return nil;
    ++created;
    if (fail_next) {
        fail_next = 0;
        [object release];
        return nil;
    }
    object->_value = value;
    return object;
}
+ (int)defaultValue { return 21; }
- (long long)add:(int)x to:(long long)y { return x + y; }
- (BOOL)matchesNumber:(NSInteger)number { return _value == number; }
- (double)scale:(float)x by:(double)y { return x * y; }
- (int)firstByte:(const unsigned char *)data { return data ? *data : -1; }
- (MEOReference *)maybe:(BOOL)present { return present ? self : nil; }
- (id)copy { return [MEOReference newWithValue:_value]; }
- (int)checkedValue:(BOOL)shouldThrow {
    if (shouldThrow)
        @throw [NSException exceptionWithName:@"MEOProbe" reason:@"expected" userInfo:nil];
    return 0;
}
- (MEOPoint)point { return (MEOPoint){7, 1.5}; }
- (MEORange)range { return (MEORange){3, 5, 8}; }
- (void)dealloc {
    ++destroyed;
    [super dealloc];
}
@end

typedef MEOReference *MEOProbeHandle;
MEOProbeHandle ref_create(NSInteger v) { return [MEOReference newWithValue:v]; }
int ref_constant(void) { return [MEOReference defaultValue]; }
__attribute__((noinline)) NSInteger ref_get(MEOProbeHandle b) { return b.value; }
void ref_set(MEOProbeHandle b, NSInteger v) { b.value = v; }
long long ref_sum(MEOProbeHandle b, int x, long long y) { return [b add:x to:y]; }
BOOL ref_flag(MEOProbeHandle b, NSInteger n) { return [b matchesNumber:n]; }
double ref_scale(MEOProbeHandle b, float x, double y) { return [b scale:x by:y]; }
int ref_byte(MEOProbeHandle b, const unsigned char *p) { return [b firstByte:p]; }
MEOProbeHandle ref_maybe(MEOProbeHandle b, BOOL present) { return [b maybe:present]; }
MEOProbeHandle ref_copy(MEOProbeHandle b) { return [b copy]; }
void ref_release(MEOProbeHandle b) { [b release]; }
NSInteger ref_nil(MEOProbeHandle b) { return [b value]; }
int ref_missing(MEOProbeHandle b) { return [b respondsToSelector:NSSelectorFromString(@"missingValue")]; }
int ref_throwing(MEOProbeHandle b) {
    @try { return [b checkedValue:YES]; }
    @catch (NSException *error) {
        return [error.name isEqualToString:@"MEOProbe"] ? -4 : -5;
    }
}
MEOPoint ref_pair(MEOProbeHandle b) { return [b point]; }
MEORange ref_large(MEOProbeHandle b) { return [b range]; }
NSUInteger ref_foundation(NSString *s) { return [s length]; }

/* Negative compile probes must never link or run. */
#if defined(TEST_UNAVAILABLE)
int ref_unavailable(MEOProbeHandle b) { return [b retired]; }
#elif defined(TEST_SIGNATURE)
int ref_mismatch(MEOProbeHandle b) { return [b firstByte:1]; }
#endif

static void encodings(void) {
    Class cls = [MEOReference class];
    SEL selectors[] = {
        @selector(newWithValue:), @selector(defaultValue), @selector(value),
        @selector(setValue:), @selector(add:to:), @selector(matchesNumber:),
        @selector(scale:by:), @selector(firstByte:), @selector(maybe:),
        @selector(copy), @selector(release), @selector(checkedValue:),
        @selector(point), @selector(range)
    };
    for (size_t i = 0; i < sizeof(selectors) / sizeof(*selectors); ++i) {
        SEL sel = selectors[i];
        Method m = i < 2 ? class_getClassMethod(cls, sel) : class_getInstanceMethod(cls, sel);
        if (m)
            printf("encoding.%s=%s\n", sel_getName(sel), method_getTypeEncoding(m));
    }
}

#include "runner.h"
