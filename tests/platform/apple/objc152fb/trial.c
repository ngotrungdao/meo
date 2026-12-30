/* The package owns all names, policy and lifetimes. The consumer can select
   a reviewed operation but cannot supply a selector, signature or pointer. */
#include "trial.h"
#include "dispatch.h"
#include <stdlib.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static DWORD thread;
static int on_main(void) { return thread == GetCurrentThreadId(); }
#else
#include <pthread.h>
static pthread_t thread;
static int started;
static int on_main(void) { return started && pthread_equal(thread, pthread_self()); }
#endif

#ifdef __OBJC__
#include "subject.inc"
#include "guarded.inc"
typedef MDEntry Slot;
typedef MEOReference *Object;
#else
typedef enum MDShape Slot;
typedef struct { int64_t value; } *Object;
static int created, destroyed, pending;
#endif

struct Trial { Object object; Slot *slots; };
static int owners, tables, status;
static const MDRequest requests[] = {
    {"defaultValue", MD_CLASS_METHOD, MD_INT, MD_FIXED_SCALAR},
    {"value", MD_INSTANCE, MD_LONG, MD_FIXED_SCALAR},
    {"setValue:", MD_INSTANCE, MD_VOID_LONG, MD_FIXED_SCALAR},
    {"add:to:", MD_INSTANCE, MD_LLONG_INT_LLONG, MD_FIXED_SCALAR},
    {"matchesNumber:", MD_INSTANCE, MD_BOOL_LONG, MD_FIXED_SCALAR},
    {"scale:by:", MD_INSTANCE, MD_DOUBLE_FLOAT_DOUBLE, MD_FIXED_SCALAR}
};
enum { COUNT = sizeof(requests) / sizeof(*requests) };

int trial_start(void) {
#ifdef _WIN32
    if (!thread)
        thread = GetCurrentThreadId();
#else
#ifdef __OBJC__
    if (!pthread_main_np())
        return MD_THREAD;
#endif
    if (!started) {
        thread = pthread_self();
        started = 1;
    }
#endif
    return on_main() ? MD_OK : MD_THREAD;
}

int trial_status(void) { return on_main() ? status : MD_THREAD; }

int trial_live(void) {
    if (!on_main())
        return MD_THREAD;
    return (owners != 0) | ((tables != 0) << 1) | ((created != destroyed) << 2) | ((pending != 0) << 3);
}

void trial_close(struct Trial *t) {
    if (!on_main() || !t)
        return;
    if (t->slots) {
        free(t->slots);
        --tables;
    }
    if (t->object) {
#ifdef __OBJC__
        [t->object release];
#else
        free(t->object);
        ++destroyed;
#endif
    }
    free(t);
    --owners;
}

static int initialize(struct Trial *t, int fault) {
#ifdef __OBJC__
    @autoreleasepool {
        @try {
            fail_next = fault == 2;
            t->object = [MEOReference newWithValue:21];
        } @catch (...) {
            return MD_EXCEPTION;
        }
    }
#else
    t->object = fault == 2 ? NULL : calloc(1, sizeof(*t->object));
    if (t->object) {
        ++created;
        t->object->value = 21;
    }
#endif
    if (!t->object)
        return MD_MEMORY;
    t->slots = fault == 3 ? NULL : calloc(COUNT, sizeof(*t->slots));
    if (!t->slots)
        return MD_MEMORY;
    ++tables;
    for (int i = 0; i < COUNT; ++i) {
        MDRequest r = requests[i];
#ifdef __OBJC__
        if (i == 3 && fault == 4)
            r.selector = "missingValue";
        int rc = md_bind(&t->slots[i], fault == 5 ? "MEOAbsentClass" : "MEOReference", r);
        if (rc)
            return rc;
#else
        if (fault == 5)
            return MD_CLASS;
        if (i == 3 && fault == 4)
            return MD_MISSING;
        t->slots[i] = r.shape;
#endif
    }
    return MD_OK;
}

struct Trial *trial_open(int fault) {
    if (!on_main())
        return NULL;
    struct Trial *t = fault == 1 ? NULL : calloc(1, sizeof(*t));
    if (!t) {
        status = MD_MEMORY;
        return NULL;
    }
    ++owners;
    status = initialize(t, fault);
    if (status) {
        trial_close(t);
        return NULL;
    }
    return t;
}

#ifdef __OBJC__
/* Invalid requests must leave both the old entry and staged output untouched. */
static int reject(struct Trial *t, int op, MDOutput *out) {
    MDEntry entry = t->slots[1];
    MDInput a = {.shape = MD_LONG};
    if (op == 8)
        return md_send(&entry, NULL, a, out);
    if (op == 9)
        return md_send(&entry, (void *)@"other", a, out);
    if (op == 10) {
        a.shape = MD_VOID_LONG;
        return md_send(&entry, t->object, a, out);
    }
    MDRequest r = requests[1];
    switch (op) {
    case 11: r.selector = "missingValue"; break;
    case 12: r.shape = MD_INT; break;
    case 13: r.kind = MD_CLASS_METHOD; break;
    case 14: r.selector = "total:"; r.review = MD_VARIADIC; break;
    case 15: r.selector = "range"; r.review = MD_AGGREGATE; break;
    case 16: r.selector = "copy"; r.review = MD_UNKNOWN; break;
    case 17: r.selector = "maybe:"; break;
    case 18: r.selector = "point"; break;
    default: return MD_UNSUPPORTED;
    }
    int rc = md_bind(&entry, "MEOReference", r);
    if (entry.selector != t->slots[1].selector || entry.cls != t->slots[1].cls ||
        entry.shape != MD_LONG || entry.kind != MD_INSTANCE)
        return 99;
    return rc;
}
#else
/* Portable behavior control, with no runtime lookup or Apple symbols. */
static int scalar(Object obj, Slot shape, MDInput a, MDOutput *out) {
    switch (shape) {
    case MD_INT: out->integer = 21; break;
    case MD_LONG: out->integer = obj->value; break;
    case MD_VOID_LONG: obj->value = a.number; break;
    case MD_LLONG_INT_LLONG: out->integer = a.first + a.number; break;
    case MD_BOOL_LONG: out->integer = obj->value == a.number; break;
    case MD_DOUBLE_FLOAT_DOUBLE: out->real = a.factor * a.multiplier; break;
    }
    return MD_OK;
}
#endif

struct Answer trial_call(struct Trial *t, int op, int first, int64_t n, float f, double d) {
    if (!on_main())
        return (struct Answer){.status = MD_THREAD};
    if (!t || !t->object)
        return (struct Answer){.status = MD_RECEIVER};
    if (op == 3 && ((first > 0 && n > INT64_MAX - first) || (first < 0 && n < INT64_MIN - first)))
        return (struct Answer){.status = MD_RANGE};
    if (op == 6 || op == 7) {
#ifdef __OBJC__
        return guarded(t->object, op, first != 0);
#else
        if (op == 6)
            return (struct Answer){.present = first != 0, .integer = first != 0};
        return first ? (struct Answer){.status = MD_EXCEPTION} : (struct Answer){.present = 1};
#endif
    }
    if ((unsigned)op >= COUNT) {
#ifdef __OBJC__
        MDOutput saved = {37, 1.5};
        int rc = reject(t, op, &saved);
        if (saved.integer != 37 || saved.real != 1.5)
            rc = 99;
#else
        int rc = op == 8 || op == 9 ? MD_RECEIVER :
                 op == 11 || op == 13 ? MD_MISSING :
                 op == 10 || op == 12 || op == 17 || op == 18 ? MD_SIGNATURE : MD_UNSUPPORTED;
#endif
        return (struct Answer){.status = rc};
    }
    MDInput a = {requests[op].shape, first, n, f, d};
    MDOutput result = {0};
#ifdef __OBJC__
    const Slot *s = &t->slots[op];
    void *receiver = s->kind == MD_CLASS_METHOD ? (void *)s->cls : (void *)t->object;
    int rc = md_send(s, receiver, a, &result);
#else
    int rc = scalar(t->object, t->slots[op], a, &result);
#endif
    if (rc)
        return (struct Answer){.status = rc};
    return (struct Answer){MD_OK, op != 2, result.integer, result.real};
}
