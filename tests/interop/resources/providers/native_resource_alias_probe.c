#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *blocks[512];
static int attempts, fail_at, runtime_live;
static void *staged;
static int stage_allocations, stage_frees;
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
static void *stage_malloc(size_t size) {
    void *p = checked_malloc(size);
    if (p) {
        if (staged) abort();
        staged = p; ++stage_allocations;
    }
    return p;
}
static void checked_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 512; ++i) if (blocks[i] == p) {
        if (p == staged) { staged = NULL; ++stage_frees; }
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
#define MEO_LIBRARY_RUNTIME
#define MEO_RUNTIME_VALIDATE
#define MEO_NATIVE_HEADERS_INCLUDED
#include "alias.c"
#undef malloc
#undef calloc
#undef free

static void *native_live[8];
static int opens, releases, calls;
static MeoLibraryContext *release_context;
/* Per-allocation ledger of real provider malloc/free, reset per call. */
static void *acquired[16];
static int released[16], ledger_count;
static int native_any(void) {
    for (int i = 0; i < 8; ++i) if (native_live[i]) return 1;
    return 0;
}
static int ledger_exact(int expected) {
    if (ledger_count != expected) return 0;
    for (int i = 0; i < ledger_count; ++i) if (released[i] != 1) return 0;
    return 1;
}
struct Record *acquire(void) {
    struct Record *p = malloc(sizeof(*p));
    if (!p || ledger_count == 16) abort();
    acquired[ledger_count] = p; released[ledger_count++] = 0;
    for (int i = 0; i < 8; ++i) if (!native_live[i]) {
        native_live[i] = p; ++opens; p->leaf.ch = 65; return p;
    }
    abort();
}
void release(struct Record *p) {
    int entry = ledger_count;
    while (entry && acquired[entry - 1] != p) --entry;
    /* A duplicate or foreign release is a hard failure. */
    if (!entry || released[entry - 1]++) abort();
    for (int i = 0; i < 8; ++i) if (native_live[i] == p) {
        if (release_context) {
            int64_t value = 123;
            if (meo_p9_aliasCase_value(release_context, &value) != MEO_LIBRARY_REENTRANT ||
                value != 123) abort();
        }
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
void pointer_bad(int **p, int *a, struct Record *record) {
    static int value = 17;
    if (!p || *p || !a || a[0] != 1 || !record || record->leaf.ch != 65) abort();
    ++calls;
    *p = &value;
    a[0] = 2;
    record->leaf.ch = 0xd800;
}
int owned_pair(struct Record **a, struct Record **b, struct Record *old, int mode) {
    if (!a || !b || a == b || *a || *b) abort();
    ++calls;
    if (mode == 1) return -7;
    *a = mode == 4 ? old : acquire();
    *b = mode == 3 ? *a : acquire();
    if (mode == 5) old->leaf.ch = 0xd800;
    return -7;
}
uint32_t owned_bad_result(struct Record **a) {
    if (!a || *a) abort();
    ++calls; *a = acquire(); return 0xd800;
}
uintmax_t owned_wide_result(struct Record **a) {
    if (!a || *a) abort();
    ++calls; *a = acquire(); return 17;
}
/* 0: [p, old, q]  1: [p, p, q]  2: [q, p, p]  3: [p, q, r] */
static void owned_three(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    if (!a || !b || !c || a == b || b == c || a == c || *a || *b || *c || !old) abort();
    ++calls;
    *a = acquire();
    *b = mode == 0 ? old : mode == 1 ? *a : acquire();
    *c = mode == 2 ? *b : acquire();
}
int owned_triple(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    owned_three(a, b, c, old, mode); return -9;
}
/* 0: [p, p, q] -> r  1: [p, q, r] -> q  2: [p, q, r] -> old  3: [p, p, q] -> p  4: [p, q, r] -> s */
struct Record *owned_triple_factory(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    owned_three(a, b, c, old, mode == 0 || mode == 3 ? 1 : 3);
    return mode == 1 ? *b : mode == 2 ? old : mode == 3 ? *a : acquire();
}
/* The first allocation is export call storage, before the fatal boundary
   and before any native entry. Its failure must leave the context usable. */
static int expected_failure(MeoLibraryContext *context, int failure, int status, int64_t result) {
    int64_t value = 99;
    if (result != 12345678) return 0;
    if (failure == 1)
        return attempts == 1 && !opens && !calls && status == MEO_LIBRARY_FAILED &&
               meo_p9_aliasCase_value(context, &value) == MEO_LIBRARY_OK && value == 7;
    return status == MEO_LIBRARY_FATAL &&
           meo_p9_aliasCase_value(context, &value) == MEO_LIBRARY_FAILED && value == 99;
}

int main(int argc, char **argv) {
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "pointer"))) return 20;
    /* Each fatal call leaves a persistent, poisoned context, not a process
       exit. Repeat contexts and sweep every runtime allocation in the call. */
    for (int mode = 0; argc == 1 && mode < 4; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (meo_p9_aliasCase_context_create(&context) != MEO_LIBRARY_OK) return 1;
            attempts = opens = releases = calls = ledger_count = 0;
            fail_at = failure;
            int status = meo_p9_aliasCase_exercise(context, mode, &result);
            fail_at = 0;
            if (opens != releases || native_any() || !ledger_exact(opens)) return 2;
            int reached = mode ? calls && (failure == 0 || attempts < failure) : status == MEO_LIBRARY_OK;
            if (status == MEO_LIBRARY_OK) {
                if (mode || result != 42 ||
                    meo_p9_aliasCase_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 3;
            } else {
                if (!expected_failure(context, failure, status, result)) return 4;
            }
            if (reached && (opens != (mode == 1 ? 3 : 2) || calls != 1)) return 5;
            if (meo_p9_aliasCase_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 6;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 7;
    }
    for (int mode = 0; argc == 1 && mode < 2; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678;
            fail_at = 0;
            if (meo_p9_aliasCase_context_create(&context) != MEO_LIBRARY_OK) return 8;
            attempts = opens = releases = calls = ledger_count = 0;
            fail_at = failure;
            int status = meo_p9_aliasCase_wide_exercise(context, mode, &result);
            fail_at = 0;
            /* The simulated result guard must fail only after native entry,
               and every acquired handle must be freed exactly once. */
            if (opens != releases || native_any() || !ledger_exact(opens)) return 9;
            if (!expected_failure(context, failure, status, result)) return 10;
            int reached = calls && (failure == 0 || attempts < failure);
            if (reached && (calls != 1 || opens != mode + 1)) return 11;
            if (meo_p9_aliasCase_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 12;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 13;
    }
    if (argc == 2) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678;
            fail_at = 0;
            if (meo_p9_aliasCase_context_create(&context) != MEO_LIBRARY_OK) return 14;
            attempts = opens = releases = calls = ledger_count = stage_allocations = stage_frees = 0;
            fail_at = failure;
            int status = meo_p9_aliasCase_pointer_exercise(context, &result);
            fail_at = 0;
            if (!expected_failure(context, failure, status, result)) return 15;
            if (opens != releases || opens > 1 || native_any() || !ledger_exact(opens) ||
                staged || stage_allocations != stage_frees) return 16;
            int reached = calls && (failure == 0 || attempts < failure);
            if (reached && (calls != 1 || opens != 1 || releases != 1 ||
                            stage_allocations != 1 || stage_frees != 1)) return 17;
            if (meo_p9_aliasCase_context_destroy(context) != MEO_LIBRARY_OK || runtime_live ||
                releases != opens || staged || stage_allocations != stage_frees) return 18;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 19;
    }
    for (int mode = 0; argc == 1 && mode < 9; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (meo_p9_aliasCase_context_create(&context) != MEO_LIBRARY_OK) return 21;
            attempts = opens = releases = calls = ledger_count = 0;
            fail_at = failure;
            release_context = context;
            int status = meo_p9_aliasCase_owned_exercise(context, mode, &result);
            release_context = NULL;
            fail_at = 0;
            if (opens != releases || native_any() || !ledger_exact(opens)) return 22;
            int reached = calls && (failure == 0 || attempts < failure);
            if (failure == 0 && (mode < 3 || mode == 7) &&
                status != (mode == 7 ? MEO_LIBRARY_EXCEPTION : MEO_LIBRARY_OK)) return 36;
            if (status == MEO_LIBRARY_OK) {
                if (mode >= 3 || result != -7 ||
                    meo_p9_aliasCase_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 23;
            } else if (status == MEO_LIBRARY_EXCEPTION) {
                if (mode != 7 || result != 12345678 ||
                    meo_p9_aliasCase_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 24;
            } else {
                if (!expected_failure(context, failure, status, result)) return 25;
            }
            if (reached && (calls != 1 || opens !=
                           (mode == 1 ? 1 : mode == 3 || mode == 4 || mode == 6 || mode == 8 ? 2 : 3))) return 26;
            if (meo_p9_aliasCase_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 27;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 28;
    }
    /* Three-output alias shapes and a direct factory result against owned
       outputs: modes 0-3 are owned_triple, 4-8 are owned_triple_factory. */
    static const int triple_opens[9] = { 3, 3, 3, 4, 4, 4, 4, 3, 5 };
    for (int mode = 0; argc == 1 && mode < 9; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 64; ++failure) {
            MeoLibraryContext *context = NULL;
            int64_t result = 12345678, value = 99;
            fail_at = 0;
            if (meo_p9_aliasCase_context_create(&context) != MEO_LIBRARY_OK) return 29;
            attempts = opens = releases = calls = ledger_count = 0;
            fail_at = failure;
            release_context = context;
            int status = meo_p9_aliasCase_triple_exercise(context, mode, &result);
            release_context = NULL;
            fail_at = 0;
            if (opens != releases || native_any() || !ledger_exact(opens)) return 30;
            int reached = calls && (failure == 0 || attempts < failure);
            if (status == MEO_LIBRARY_OK) {
                if ((mode != 3 && mode != 8) || result != (mode == 3 ? -9 : 42) ||
                    meo_p9_aliasCase_value(context, &value) != MEO_LIBRARY_OK || value != 7) return 31;
            } else if (!expected_failure(context, failure, status, result)) {
                return 32;
            }
            if (reached && (calls != 1 || !ledger_exact(triple_opens[mode]) ||
                            ((mode == 3 || mode == 8) != (status == MEO_LIBRARY_OK)))) return 33;
            if (meo_p9_aliasCase_context_destroy(context) != MEO_LIBRARY_OK || runtime_live) return 34;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 35;
    }
    return 0;
}
