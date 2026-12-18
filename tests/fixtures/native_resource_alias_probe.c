#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void *blocks[512];
static int attempts, fail_at, runtime_live;
static void *track(void *p) {
    if (!p) return NULL;
    for (int i = 0; i < 512; ++i) if (!blocks[i]) {
        blocks[i] = p; ++runtime_live; return p;
    }
    abort();
}
static void *checked_malloc(size_t size) {
    return ++attempts == fail_at ? NULL : track(malloc(size));
}
static void *checked_calloc(size_t count, size_t size) {
    return ++attempts == fail_at ? NULL : track(calloc(count, size));
}
static void checked_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 512; ++i) if (blocks[i] == p) {
        blocks[i] = NULL; --runtime_live; free(p); return;
    }
    abort();
}
struct Leaf { uint32_t ch; };
struct Record { struct Leaf leaf; };
struct WideBox { uintmax_t wide; };
#define malloc checked_malloc
#define calloc checked_calloc
#define free checked_free
#define VO4_LIBRARY_RUNTIME
#define VO4_RUNTIME_VALIDATE
#define VO4_NATIVE_HEADERS_INCLUDED
#include "alias.c"
#undef malloc
#undef calloc
#undef free

static void *native_live[3];
static int opens, releases, calls;
struct Record *acquire(void) {
    struct Record *p = malloc(sizeof(*p));
    if (!p) abort();
    for (int i = 0; i < 3; ++i) if (!native_live[i]) {
        native_live[i] = p; ++opens; p->leaf.ch = 65; return p;
    }
    abort();
}
void release(struct Record *p) {
    for (int i = 0; i < 3; ++i) if (native_live[i] == p) {
        native_live[i] = NULL; ++releases; free(p); return;
    }
    abort();
}
struct Record *copy_bad(struct Record *a, void *b, const struct Record *again, int mode) {
    if (a != again || a == b) abort();
    ++calls;
    if (!mode) return NULL;
    struct Record *result = mode == 1 ? acquire() : mode == 2 ? a : b;
    a->leaf.ch = 0xd800;
    return result;
}
int wide_result(struct WideBox *a) {
    if (!a || a[0].wide != 1) abort();
    a[0].wide = 2;
    ++calls;
    return 17;
}
struct Record *wide_factory(struct WideBox *a) {
    struct Record *result = acquire();
    wide_result(a);
    return result;
}
int main(void) {
    /* Each fatal call leaves a persistent, poisoned context, not a process
       exit. Repeat contexts and sweep every runtime allocation in the call. */
    for (int mode = 0; mode < 4; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            VoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (vo4_p5_alias_context_create(&context) != VO4_LIBRARY_OK) return 1;
            attempts = opens = releases = calls = 0;
            fail_at = failure;
            int status = vo4_p5_alias_exercise(context, mode, &result);
            fail_at = 0;
            if (opens != releases || native_live[0] || native_live[1] || native_live[2]) return 2;
            int reached = mode ? calls && (failure == 0 || attempts < failure) : status == VO4_LIBRARY_OK;
            if (status == VO4_LIBRARY_OK) {
                if (mode || result != 42 ||
                    vo4_p5_alias_value(context, &value) != VO4_LIBRARY_OK || value != 7) return 3;
            } else {
                if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                    vo4_p5_alias_value(context, &value) != VO4_LIBRARY_FAILED || value != 99) return 4;
            }
            if (reached && (opens != (mode == 1 ? 3 : 2) || calls != 1)) return 5;
            if (vo4_p5_alias_context_destroy(context) != VO4_LIBRARY_OK || runtime_live) return 6;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 7;
    }
    for (int mode = 0; mode < 2; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            VoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (vo4_p5_alias_context_create(&context) != VO4_LIBRARY_OK) return 8;
            attempts = opens = releases = calls = 0;
            fail_at = failure;
            int status = vo4_p5_alias_wide_exercise(context, mode, &result);
            fail_at = 0;
            /* The simulated result guard must fail only after native entry,
               and every acquired handle must be freed exactly once. */
            if (opens != releases || native_live[0] || native_live[1] || native_live[2]) return 9;
            if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                vo4_p5_alias_value(context, &value) != VO4_LIBRARY_FAILED || value != 99) return 10;
            int reached = calls && (failure == 0 || attempts < failure);
            if (reached && (calls != 1 || opens != mode + 1)) return 11;
            if (vo4_p5_alias_context_destroy(context) != VO4_LIBRARY_OK || runtime_live) return 12;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 13;
    }
    return 0;
}
