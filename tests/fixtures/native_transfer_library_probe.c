#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void *blocks[512];
static int attempts, fail_at, runtime_live;
static void *tracked(void *p) {
    if (!p) return NULL;
    for (int i = 0; i < 512; ++i) if (!blocks[i]) {
        blocks[i] = p; ++runtime_live; return p;
    }
    abort();
}
static void *checked_malloc(size_t size) {
    return ++attempts == fail_at ? NULL : tracked(malloc(size));
}
static void *checked_calloc(size_t count, size_t size) {
    return ++attempts == fail_at ? NULL : tracked(calloc(count, size));
}
static void checked_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 512; ++i) if (blocks[i] == p) {
        blocks[i] = NULL; --runtime_live; free(p); return;
    }
    abort();
}
struct Leaf { uint32_t ch; };
struct Item { uint32_t ch; int mode; struct Leaf leaf; };
struct Other { uint32_t ch; };
#define malloc checked_malloc
#define calloc checked_calloc
#define free checked_free
#define MEO_LIBRARY_RUNTIME
#define MEO_RUNTIME_VALIDATE
#define MEO_NATIVE_HEADERS_INCLUDED
#include "pilot.c"
#undef malloc
#undef calloc
#undef free

static struct Item *native_live, *pending;
static int opens, meo_releases, c_releases, calls, taken;
static struct Other *other_live;
static int other_opens, other_releases;
struct Item *acquire(int mode) {
    if (native_live) abort();
    native_live = malloc(sizeof(*native_live));
    if (!native_live) abort();
    native_live->ch = native_live->leaf.ch = 65;
    native_live->mode = mode; ++opens;
    return native_live;
}
static void freed(struct Item *p) {
    if (!p || p != native_live) abort();
    native_live = NULL; free(p);
}
void release(struct Item *p) { ++meo_releases; freed(p); }
_Bool queue_take(struct Item *p) {
    ++calls;
    if (p != native_live) abort();
    if (p->mode >= 7) {
        p->leaf.ch = 0xd800; /* direct char4 stays valid */
        if (p->mode == 7) return 0;
        ++taken; ++c_releases; freed(p); return 1;
    }
    if (p->mode == 1 || p->mode == 2 || p->mode == 5) {
        ++taken; p->ch = 0xd800;
        if (p->mode == 2) pending = p;
        else { ++c_releases; freed(p); }
        return 1;
    }
    if (p->mode == 3) p->ch = 0xd800;
    return 0;
}
_Bool queue_false(struct Item *p) {
    ++calls;
    if (p != native_live) abort();
    if (p->mode == 0 || p->mode == 3 || p->mode == 4) {
        if (p->mode == 3) p->leaf.ch = 0xd800;
        ++taken; ++c_releases; freed(p);
        return 0;
    }
    if (p->mode == 2) p->leaf.ch = 0xd800;
    return 1;
}
int status_zero(struct Item *p) {
    ++calls; if (p != native_live) abort();
    int result = p->mode % 2 ? -1 : 0;
    if (!result) { ++taken; ++c_releases; freed(p); }
    return result;
}
int status_nonzero(struct Item *p) {
    ++calls; if (p != native_live) abort();
    int result = p->mode % 2 ? -1 : 0;
    if (result) { ++taken; ++c_releases; freed(p); }
    return result;
}
_Bool queue_always(struct Item *p) {
    ++calls; if (p != native_live) abort();
    ++taken; p->ch = 0xd800; ++c_releases; freed(p);
    return 0;
}
void consume(struct Item *p) {
    ++calls; if (p != native_live) abort();
    ++taken; p->leaf.ch = 0xd800; ++c_releases; freed(p);
}
uint32_t *pointer_bad(struct Item *p) {
    static uint32_t invalid = 0xd800;
    ++calls; if (p != native_live) abort();
    ++taken; ++c_releases; freed(p); return &invalid;
}
struct Other *acquire_other(void) {
    if (other_live) abort();
    other_live = malloc(sizeof(*other_live)); if (!other_live) abort();
    other_live->ch = 65; ++other_opens; return other_live;
}
void release_other(struct Other *p) {
    if (!p || p != other_live) abort();
    other_live = NULL; ++other_releases; free(p);
}
_Bool mixed(struct Item *p, const struct Other *other, uint32_t *ch) {
    if (p != native_live || other != other_live || other->ch != 65) abort();
    ++calls; *ch = 0xd800;
    if (p->mode) { ++taken; ++c_releases; freed(p); return 1; }
    return 0;
}
int status_mixed(struct Item *p, const struct Other *other, uint32_t *ch) {
    if (p != native_live || other != other_live || other->ch != 65) abort();
    ++calls; *ch = 0xd800;
    if (p->mode) { ++taken; ++c_releases; freed(p); return -1; }
    return 0;
}
/* The first allocation is export call storage, before the fatal boundary
   and before any native entry. Its failure must leave the context usable. */
static int expected_failure(MeoLibraryContext *context, int failure, int status, int64_t result) {
    int64_t value = 99;
    if (result != 12345678) return 0;
    if (failure == 1)
        return attempts == 1 && !opens && !calls && status == MEO_LIBRARY_FAILED &&
               meo_p5_pilot_value(context, &value) == MEO_LIBRARY_OK && value == 7;
    return status == MEO_LIBRARY_FATAL &&
           meo_p5_pilot_value(context, &value) == MEO_LIBRARY_FAILED && value == 99;
}

int main(void) {
#ifdef SIMULATED_WIDE_TRANSFER
    for (int policy = 0; policy < 2; ++policy) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678;
            fail_at = 0;
            if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 60;
            attempts = opens = meo_releases = c_releases = calls = taken = 0;
            fail_at = failure;
            int status = meo_p5_pilot_exercise_status(context, 1, policy, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (native_live || opens != meo_releases + c_releases ||
                meo_releases != opens - taken || c_releases != taken ||
                !expected_failure(context, failure, status, result))
                return 61;
            if (reached && (opens != 1 || calls != 1 || taken != policy)) {
                fprintf(stderr, "wide policy=%d failure=%d attempts=%d opens=%d calls=%d taken=%d\n",
                        policy, failure, attempts, opens, calls, taken);
                return 62;
            }
            if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 63;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 64;
    }
    return 0;
#else
    for (int policy = 0; policy < 2; ++policy) {
        for (int mode = 0; mode < 4; ++mode) {
            int completed = 0;
            for (int failure = 0; failure < 100; ++failure) {
                MeoLibraryContext *context = NULL;
                int64_t result = 12345678, value = 99;
                fail_at = 0;
                if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 50;
                attempts = opens = meo_releases = c_releases = calls = taken = 0;
                fail_at = failure;
                int status = meo_p5_pilot_exercise_status(context, mode, policy, &result);
                fail_at = 0;
                int reached = failure == 0 || attempts < failure;
                if (native_live || opens != meo_releases + c_releases ||
                    meo_releases != opens - taken || c_releases != taken) return 51;
                if (status == MEO_LIBRARY_OK) {
                    if (mode >= 2 || result != 42 ||
                        meo_p5_pilot_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 52;
                } else if (!expected_failure(context, failure, status, result))
                    return 53;
                if (reached && (opens != 1 || calls != 1 ||
                    taken != ((mode % 2 != 0) == policy) ||
                    status != (mode >= 2 ? MEO_LIBRARY_FATAL : MEO_LIBRARY_OK))) return 54;
                if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 55;
                if (failure && reached) { completed = 1; break; }
            }
            if (!completed) return 56;
        }
    }
    for (int mode = 0; mode < 10; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 1;
            attempts = opens = meo_releases = c_releases = calls = taken = 0;
            fail_at = failure;
            int status = meo_p5_pilot_exercise(context, mode, &result);
            fail_at = 0;
            /* The provider, not Meo, releases retained successful transfers. */
            if (pending) {
                ++c_releases; freed(pending); pending = NULL;
            }
            if (native_live || opens != meo_releases + c_releases ||
                meo_releases != opens - taken || c_releases != taken) return 2;
            int reached = failure == 0 || attempts < failure;
            if (status == MEO_LIBRARY_OK) {
                if ((mode >= 3 && mode != 8) || result != 42 ||
                    meo_p5_pilot_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 3;
            } else if (!expected_failure(context, failure, status, result))
                return 4;
            if (reached && (opens != 1 || calls != (mode != 4))) return 5;
            if (reached) {
                int expected_taken = mode == 1 || mode == 2 || mode == 5 || mode == 8 || mode == 9;
                int expected_fatal = mode >= 3 && mode != 8;
                /* Include exact counts and status on the uninjected path:
                   false nested mutation must be fatal, not silently succeed;
                   true nested free must succeed unless a later fault occurs. */
                if (taken != expected_taken || c_releases != expected_taken ||
                    meo_releases != 1 - expected_taken ||
                    status != (expected_fatal ? MEO_LIBRARY_FATAL : MEO_LIBRARY_OK)) return 8;
            }
            if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 6;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 7;
    }
    /* Repeat the library poison/cleanup allocation sweep for false-conditional
       bool and unconditional bool/void ownership policies. */
    for (int always = 0; always < 2; ++always) {
        for (int mode = 0; mode < 5; ++mode) {
            int completed = 0;
            for (int failure = 0; failure < 100; ++failure) {
                MeoLibraryContext *context = NULL;
                int64_t result = 12345678, value = 99;
                fail_at = 0;
                if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 20;
                attempts = opens = meo_releases = c_releases = calls = taken = 0;
                fail_at = failure;
                int status = always ? meo_p5_pilot_exercise_always(context, mode, &result) :
                                      meo_p5_pilot_exercise_false(context, mode, &result);
                fail_at = 0;
                if (native_live || opens != meo_releases + c_releases ||
                    meo_releases != opens - taken || c_releases != taken) return 21;
                int reached = failure == 0 || attempts < failure;
                int expected_fatal = always ? mode == 4 :
                                     (mode == 2 || mode == 4);
                if (status == MEO_LIBRARY_OK) {
                    if (expected_fatal || result != 42 ||
                        meo_p5_pilot_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 22;
                } else if (!expected_failure(context, failure, status, result))
                    return 23;
                if (reached && (opens != 1 || calls != 1)) return 24;
                if (reached) {
                    int expected_taken = always || mode == 0 || mode == 3 || mode == 4;
                    if (taken != expected_taken || c_releases != expected_taken ||
                        meo_releases != 1 - expected_taken ||
                        status != (expected_fatal ? MEO_LIBRARY_FATAL : MEO_LIBRARY_OK)) return 25;
                }
                if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 26;
                if (failure && reached) { completed = 1; break; }
            }
            if (!completed) return 27;
        }
    }
    for (int integer = 0; integer < 2; ++integer) for (int mode = 0; mode < 2; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678;
            fail_at = 0;
            if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 30;
            attempts = opens = meo_releases = c_releases = calls = taken = 0;
            other_opens = other_releases = 0;
            fail_at = failure;
            int status = integer ? meo_p5_pilot_exercise_status_mixed(context, mode, &result) :
                                   meo_p5_pilot_exercise_mixed(context, mode, &result);
            fail_at = 0;
            if (native_live || other_live || opens != meo_releases + c_releases ||
                meo_releases != opens - taken || c_releases != taken ||
                other_opens != other_releases || !expected_failure(context, failure, status, result))
                return 31;
            int reached = failure == 0 || attempts < failure;
            if (reached && (opens != 1 || other_opens != 1 || calls != 1 || taken != mode))
                return 32;
            if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 33;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 34;
    }
    {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678;
            fail_at = 0;
            if (meo_p5_pilot_context_create(&context) != MEO_LIBRARY_OK) return 40;
            attempts = opens = meo_releases = c_releases = calls = taken = 0;
            fail_at = failure;
            int status = meo_p5_pilot_exercise_pointer_bad(context, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (native_live || opens != meo_releases + c_releases ||
                !expected_failure(context, failure, status, result))
                return 41;
            if (reached && (opens != 1 || calls != 1 || c_releases != 1 ||
                            meo_releases != 0 || taken != 1)) return 42;
            if (meo_p5_pilot_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 43;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 44;
    }
    return 0;
#endif
}
