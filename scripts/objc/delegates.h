/* Reviewed native-only, synchronous registrations. The provider may call
   during attach or detach. No observer ever points back to its owner. */
#pragma once
#include "owners.h"

typedef struct {
    int active;
    int64_t last;
} MbListenerState;

static inline void mb_changed(MbListenerState *state, int64_t value) {
    if (!MB_THREAD() || !state->active) {
        MB_EVENT(suppressed);
        return;
    }
    state->last = value;
#ifdef MB_OBSERVE_CHANGE
    MB_OBSERVE_CHANGE(state->last);
#endif
    MB_EVENT(delivered);
}

static inline int mb_reply(MbListenerState *state, int answer) {
    return MB_THREAD() && state->active ? answer : 0;
}

#ifdef __OBJC__
static inline int mb_bind_inherited(MDEntry *entry, const char *leaf, const char *base, MDRequest request) {
    MDEntry parent;
    int status = md_bind(&parent, base, request);
    if (!status) status = md_bind(entry, leaf, request);
    if (status) return status;
    return class_getSuperclass(entry->cls) == parent.cls ? MD_OK : MD_RECEIVER;
}

/* Check the declared requirement as well as the concrete implementation.
   A class may claim conformance without implementing the required method. */
static inline int mb_listener_method(Class cls, Protocol *protocol, SEL selector,
                                     const char *encoding, int required, int implemented) {
    struct objc_method_description desc =
        protocol_getMethodDescription(protocol, selector, required, YES);
    if (!desc.name || !desc.types || strcmp(desc.types, encoding)) return MD_SIGNATURE;
    Method method = class_getInstanceMethod(cls, selector);
    if (!method) return implemented ? MD_MISSING : MD_OK;
    const char *actual = method_getTypeEncoding(method);
    return implemented && actual && !strcmp(actual, encoding) ? MD_OK : MD_SIGNATURE;
}

static inline int mb_check_listener(Class cls, Protocol *protocol, SEL notice, SEL reply, int implemented) {
    if (!protocol) return MD_RECEIVER;
    /* A superclass may be the one that adopted the protocol. Still check
       every actual implementation on the most-derived receiver below. */
    Class adopter = cls;
    while (adopter && !class_conformsToProtocol(adopter, protocol))
        adopter = class_getSuperclass(adopter);
    if (!adopter) return MD_RECEIVER;
    int status = mb_listener_method(cls, protocol, notice, "v24@0:8q16", 1, 1);
    if (status) return status;
    return mb_listener_method(cls, protocol, reply, "i16@0:8", 0, implemented);
}
#define MB_LISTENER_DROP(listener) [(listener) release]
#else
/* Explicit C controls implement the provider's registration and retention. */
typedef struct {
    MbListenerState state;
    int refs, optional, answer;
} MbPortableListener;

static inline MbPortableListener *mb_listener_new(int optional, int answer) {
    MbPortableListener *p = calloc(1, sizeof *p);
    if (p) {
        p->refs = 1;
        p->optional = optional;
        p->answer = answer;
        MB_EVENT(listener_open);
    }
    return p;
}

static inline void mb_listener_drop(MbPortableListener *p) {
    if (--p->refs == 0) {
        MB_EVENT(listener_close);
        free(p);
    }
}
#define MB_LISTENER_DROP(listener) mb_listener_drop(listener)
#endif
