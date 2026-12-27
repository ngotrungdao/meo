/* Compile privately into the author's dylib with hidden visibility. */
#include "dispatch.h"
#include <objc/message.h>
#include <pthread.h>
#include <string.h>
#include <TargetConditionals.h>

#if !TARGET_OS_OSX || !defined(__arm64__) || __has_feature(objc_arc)
#error This dispatch profile requires macOS arm64 and manual reference counting
#endif

_Static_assert(sizeof(long) == 8 && sizeof(long long) == 8 && sizeof(int) == 4 &&
               sizeof(BOOL) == 1 && __builtin_types_compatible_p(BOOL, _Bool) &&
               sizeof(double) == 8 && sizeof(float) == 4, "unreviewed ABI");

/* Full encodings for this target, including implicit receiver and selector.
   No coercion, stripping qualifiers, forwarding or guessed result storage. */
static const char *const encodings[] = {
    [MD_INT] = "i16@0:8",
    [MD_LONG] = "q16@0:8",
    [MD_VOID_LONG] = "v24@0:8q16",
    [MD_LLONG_INT_LLONG] = "q28@0:8i16q20",
    [MD_BOOL_LONG] = "B24@0:8q16",
    [MD_DOUBLE_FLOAT_DOUBLE] = "d28@0:8f16d20"
};

int md_bind(MDEntry *out, const char *class_name, MDRequest r) {
    if (!pthread_main_np())
        return MD_THREAD;
    if (!out || !class_name || !*class_name || !r.selector || !*r.selector ||
        (r.kind != MD_INSTANCE && r.kind != MD_CLASS_METHOD) ||
        r.review != MD_FIXED_SCALAR || (unsigned)r.shape >= sizeof(encodings) / sizeof(*encodings))
        return MD_UNSUPPORTED;

    MDEntry next = {0};
    @autoreleasepool {
        @try {
            next.cls = objc_lookUpClass(class_name);
            if (!next.cls)
                return MD_CLASS;
            next.selector = sel_registerName(r.selector);
            if (!next.selector)
                return MD_MISSING;
            Method m = r.kind == MD_CLASS_METHOD
                ? class_getClassMethod(next.cls, next.selector)
                : class_getInstanceMethod(next.cls, next.selector);
            if (!m)
                return MD_MISSING;
            const char *encoding = method_getTypeEncoding(m);
            if (!encoding || strcmp(encoding, encodings[r.shape]))
                return MD_SIGNATURE;
            next.kind = r.kind;
            next.shape = r.shape;
        } @catch (...) {
            return MD_EXCEPTION;
        }
    }
    *out = next;
    return MD_OK;
}

int md_send(const MDEntry *e, void *receiver, MDInput a, MDOutput *out) {
    if (!pthread_main_np())
        return MD_THREAD;
    if (!e || !out || !receiver || !e->cls || !e->selector)
        return MD_RECEIVER;
    if (e->shape != a.shape)
        return MD_SIGNATURE;

    MDOutput value = {0};
    @autoreleasepool {
        @try {
            id obj = (id)receiver;
            SEL sel = e->selector;
            if (e->kind == MD_CLASS_METHOD ? obj != (id)e->cls : object_getClass(obj) != e->cls)
                return MD_RECEIVER;
            switch (e->shape) {
            case MD_INT:
                value.integer = ((int (*)(id, SEL))objc_msgSend)(obj, sel);
                break;
            case MD_LONG:
                value.integer = ((long (*)(id, SEL))objc_msgSend)(obj, sel);
                break;
            case MD_VOID_LONG:
                ((void (*)(id, SEL, long))objc_msgSend)(obj, sel, a.number);
                break;
            case MD_LLONG_INT_LLONG:
                value.integer = ((long long (*)(id, SEL, int, long long))objc_msgSend)(
                    obj, sel, a.first, a.number);
                break;
            case MD_BOOL_LONG:
                value.integer = ((BOOL (*)(id, SEL, long))objc_msgSend)(obj, sel, a.number) ? 1 : 0;
                break;
            case MD_DOUBLE_FLOAT_DOUBLE:
                value.real = ((double (*)(id, SEL, float, double))objc_msgSend)(
                    obj, sel, a.factor, a.multiplier);
                break;
            default:
                return MD_UNSUPPORTED;
            }
        } @catch (...) {
            return MD_EXCEPTION;
        }
    }
    *out = value;
    return MD_OK;
}
