/* Private author support. Only reviewed, fixed signatures on a sealed receiver.
   Names are package constants. Never accept a class or selector from a caller.
   Bind, use and discard entries on the main thread while the image is loaded.
   The owner guarantees stable method definitions and a live receiver. */
#ifndef MEO_OBJC_DISPATCH_H
#define MEO_OBJC_DISPATCH_H
#include <stdint.h>

enum MDStatus {
    MD_OK = 0, MD_RECEIVER = -1, MD_CLASS = -2, MD_MISSING = -3,
    MD_EXCEPTION = -4, MD_THREAD = -5, MD_SIGNATURE = -6,
    MD_UNSUPPORTED = -7, MD_RANGE = -8, MD_MEMORY = -9
};

enum MDShape {
    MD_INT, MD_LONG, MD_VOID_LONG, MD_LLONG_INT_LLONG,
    MD_BOOL_LONG, MD_DOUBLE_FLOAT_DOUBLE
};

enum MDKind { MD_INSTANCE, MD_CLASS_METHOD };
/* Encodings alone cannot identify variadics, availability or ownership. */
enum MDReview { MD_UNKNOWN, MD_VARIADIC, MD_AGGREGATE, MD_FIXED_SCALAR };

typedef struct {
    const char *selector;
    enum MDKind kind;
    enum MDShape shape;
    enum MDReview review;
} MDRequest;

typedef struct {
    enum MDShape shape;
    int first;
    int64_t number;
    float factor;
    double multiplier;
} MDInput;

typedef struct {
    int64_t integer;
    double real;
} MDOutput;

#ifdef __APPLE__
#include <objc/runtime.h>
/* Store runtime-owned identities by value, never an object, IMP or name buffer. */
typedef struct {
    Class cls;
    SEL selector;
    enum MDKind kind;
    enum MDShape shape;
} MDEntry;

/* Each destination is unchanged on failure. Class calls take the exact Class
   as receiver. Instance calls borrow a live object for this invocation only. */
int md_bind(MDEntry *out, const char *class_name, MDRequest request);
int md_send(const MDEntry *entry, void *receiver, MDInput input, MDOutput *out);
#endif
#endif
