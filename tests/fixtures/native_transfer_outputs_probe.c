/* Runtime allocation injection and persistent library failure contracts. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static void *runtime_blocks[512];
static int attempts, fail_at, runtime_live;
static void *tracked(void *p) {
    if (!p) return NULL;
    for (int i = 0; i < 512; ++i) if (!runtime_blocks[i]) {
        runtime_blocks[i] = p; ++runtime_live; return p;
    }
    abort();
}
static void *checked_malloc(size_t n) {
    return ++attempts == fail_at ? NULL : tracked(malloc(n));
}
static void *checked_calloc(size_t n, size_t s) {
    return ++attempts == fail_at ? NULL : tracked(calloc(n, s));
}
static void checked_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 512; ++i) if (runtime_blocks[i] == p) {
        runtime_blocks[i] = NULL; --runtime_live; free(p); return;
    }
    abort();
}
#include "native_transfer_outputs_provider.c"
#define malloc checked_malloc
#define calloc checked_calloc
#define free checked_free
#define VO4_LIBRARY_RUNTIME
#define VO4_RUNTIME_VALIDATE
#define VO4_NATIVE_HEADERS_INCLUDED
#include "combo.c"
#undef malloc
#undef calloc
#undef free

int main(void) {
    for (int neq = 0; neq < 2; ++neq)
        for (int scenario = 0; scenario < 3; ++scenario) {
            int mode = scenario == 2 ? 8 : scenario;
            int completed = 0;
            for (int failure = 0; failure < 100; ++failure) {
                VoLibraryContext *ctx = NULL;
                int64_t result = 12345678, sentinel = 987654;
                fail_at = 0;
                if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 40;
                attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
                combo_calls = combo_reuses = 0; fail_at = failure;
                int status = vo4_p5_pilot_literal(ctx, mode, neq, &result);
                fail_at = 0;
                int reached = failure == 0 || attempts < failure;
                if (combo_opens != combo_vo_frees + combo_c_frees) return 41;
                for (int i = 0; i < 16; ++i) if (combo_live[i]) return 42;
                if (reached && (combo_calls != 1 || combo_c_frees != (mode != 0) ||
                    status != (mode == 8 ? VO4_LIBRARY_FATAL : VO4_LIBRARY_OK))) return 43;
#ifndef COMBO_REAL_ALLOC
                if (reached && mode != 0 && combo_reuses != 1) return 44;
#endif
                if (status == VO4_LIBRARY_OK) {
                    if (result != 42 || vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK ||
                        sentinel != 7) return 45;
                } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                           vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                           sentinel != 987654) return 46;
                if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 47;
                if (failure && reached) { completed = 1; break; }
            }
            if (!completed) return 48;
        }
    for (int mode = 0; mode < 2; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            VoLibraryContext *ctx = NULL;
            int64_t result = 12345678, sentinel = 987654;
            fail_at = 0;
            if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 30;
            attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
            combo_calls = combo_reuses = 0; fail_at = failure;
            int status = vo4_p5_pilot_pair_always(ctx, mode, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (combo_opens != combo_vo_frees + combo_c_frees) return 31;
            for (int i = 0; i < 16; ++i) if (combo_live[i]) return 32;
            if (reached && (combo_calls != 1 || combo_c_frees != 1 + mode ||
                status != VO4_LIBRARY_OK)) return 33;
#ifndef COMBO_REAL_ALLOC
            if (reached && combo_reuses != 1) return 34;
#endif
            if (status == VO4_LIBRARY_OK) {
                if (result != 42 || vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK ||
                    sentinel != 7) return 35;
            } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                       vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                       sentinel != 987654) return 36;
            if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 37;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 38;
    }
    for (int mode = 0; mode < 3; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            VoLibraryContext *ctx = NULL;
            int64_t result = 12345678, sentinel = 987654;
            fail_at = 0;
            if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 20;
            attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
            combo_calls = combo_reuses = 0; fail_at = failure;
            int status = vo4_p5_pilot_pair(ctx, mode, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (combo_opens != combo_vo_frees + combo_c_frees) return 21;
            for (int i = 0; i < 16; ++i) if (combo_live[i]) return 22;
            if (reached && (combo_calls != 1 || combo_c_frees != 1 ||
                status != (mode == 2 ? VO4_LIBRARY_FATAL : VO4_LIBRARY_OK))) return 23;
#ifndef COMBO_REAL_ALLOC
            if (reached && combo_reuses != 1) return 24;
#endif
            if (status == VO4_LIBRARY_OK) {
                if (result != 42 || vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK ||
                    sentinel != 7) return 25;
            } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                       vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                       sentinel != 987654) return 26;
            if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 27;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 28;
    }
    for (int mode = 0; mode < 5; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            VoLibraryContext *ctx = NULL;
            int64_t result = 12345678, sentinel = 987654;
            fail_at = 0;
            if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 10;
            attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
            combo_calls = combo_reuses = 0; fail_at = failure;
            int status = vo4_p5_pilot_direct(ctx, mode, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (combo_opens != combo_vo_frees + combo_c_frees) return 11;
            for (int i = 0; i < 16; ++i) if (combo_live[i]) return 12;
            if (reached && (combo_calls != 1 || combo_c_frees != (mode == 1 || mode == 3) ||
                status != (mode == 2 ? VO4_LIBRARY_FATAL : VO4_LIBRARY_OK))) return 13;
#ifndef COMBO_REAL_ALLOC
            if (reached && mode == 1 && combo_reuses != 1) return 14;
#endif
            if (status == VO4_LIBRARY_OK) {
                if (result != 42 ||
                    vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK || sentinel != 7) return 15;
            } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                       vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                       sentinel != 987654) return 16;
            if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 17;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 18;
    }
    for (int factory = 0; factory < 2; ++factory)
        for (int mode = 0; mode < 21; ++mode) {
            /* A factory's NULL/non-NULL status, NOT an arbitrary integer or
               boolean interpretation, is its declared transfer condition. */
            int allowed = factory ?
                mode == 0 || mode == 1 || mode == 5 || mode == 6 || mode == 7 ||
                mode == 10 || mode == 11 || mode == 12 || mode == 14 ||
                mode == 15 || mode == 16 || mode == 17 || mode == 20 :
                mode != 5 && mode != 6 && mode != 7 && mode != 10 &&
                mode != 11 && mode != 12 && mode != 14 && mode != 15 && mode != 16;
            if (!allowed) continue;
            int fatal = mode == 2 || mode == 3 || mode == 4 || mode == 5 ||
                mode == 6 || mode == 8 || mode == 9 || mode == 10 ||
                mode == 13 || mode == 14 || mode == 15 || mode == 16 ||
                mode == 17 || mode == 18 || mode == 19 || mode == 20;
            int taken = mode == 1 || mode == 3 || mode == 5 || mode == 7 ||
                mode == 8 || mode == 10 || mode == 12 || mode == 14 ||
                mode == 15 || mode == 17 || mode == 19;
            int completed = 0;
            for (int failure = 0; failure < 100; ++failure) {
                VoLibraryContext *ctx = NULL;
                int64_t result = 12345678, sentinel = 987654;
                fail_at = 0;
                if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 1;
                attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
                combo_calls = combo_reuses = 0; fail_at = failure;
                int status = vo4_p5_pilot_exercise(ctx, mode, factory, &result);
                fail_at = 0;
                int reached = failure == 0 || attempts < failure;
                if (combo_opens != combo_vo_frees + combo_c_frees) return 2;
                for (int i = 0; i < 16; ++i) if (combo_live[i]) return 3;
                if (reached && (combo_calls != 1 || combo_c_frees != taken ||
                    status != (fatal ? VO4_LIBRARY_FATAL : VO4_LIBRARY_OK))) {
                    fprintf(stderr, "combo factory=%d mode=%d failure=%d status=%d calls=%d frees=%d\n",
                            factory, mode, failure, status, combo_calls, combo_c_frees);
                    return 4;
                }
#ifndef COMBO_REAL_ALLOC
                if (reached && taken && combo_reuses != 1) return 5;
#endif
                if (status == VO4_LIBRARY_OK) {
                    if (result != 42 ||
                        vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK ||
                        sentinel != 7) return 6;
                } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                           vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                           sentinel != 987654) return 7;
                if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 8;
                if (failure && reached) { completed = 1; break; }
            }
            if (!completed) return 9;
        }
    for (int mode = 0; mode < 2; ++mode) {
        int completed = 0;
        for (int failure = 0; failure < 100; ++failure) {
            VoLibraryContext *ctx = NULL;
            int64_t result = 12345678, sentinel = 987654;
            fail_at = 0;
            if (vo4_p5_pilot_context_create(&ctx) != VO4_LIBRARY_OK) return 50;
            attempts = combo_opens = combo_vo_frees = combo_c_frees = 0;
            combo_calls = combo_reuses = 0; fail_at = failure;
            int status = vo4_p5_pilot_mixed(ctx, mode, &result);
            fail_at = 0;
            int reached = failure == 0 || attempts < failure;
            if (combo_opens != combo_vo_frees + combo_c_frees) return 51;
            for (int i = 0; i < 16; ++i) if (combo_live[i]) return 52;
            if (reached && (combo_calls != 1 || combo_c_frees != mode ||
                status != VO4_LIBRARY_OK)) return 53;
            if (status == VO4_LIBRARY_OK) {
                if (result != 42 || vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_OK ||
                    sentinel != 7) return 54;
            } else if (status != VO4_LIBRARY_FATAL || result != 12345678 ||
                       vo4_p5_pilot_value(ctx, &sentinel) != VO4_LIBRARY_FAILED ||
                       sentinel != 987654) return 55;
            if (vo4_p5_pilot_context_destroy(ctx) != VO4_LIBRARY_OK || runtime_live) return 56;
            if (failure && reached) { completed = 1; break; }
        }
        if (!completed) return 57;
    }
    return 0;
}
