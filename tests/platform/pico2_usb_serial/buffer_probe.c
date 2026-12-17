#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "buffer_bridge.h"

static void *probe_live[32];
static size_t probe_count;
static size_t probe_attempts;
static size_t probe_fail_at;
static size_t probe_live_at_failure;
static int probe_failed;
static int probe_exit_code;
static int probe_boundary_active;
static jmp_buf probe_boundary;

static void *probe_track(void *pointer) {
    if (!pointer) return NULL;
    for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i) {
        if (!probe_live[i]) {
            probe_live[i] = pointer;
            ++probe_count;
            return pointer;
        }
    }
    abort();
}

static int probe_should_fail(void) {
    ++probe_attempts;
    if (probe_attempts != probe_fail_at) return 0;
    probe_failed = 1;
    probe_live_at_failure = probe_count;
    return 1;
}

static void *probe_malloc(size_t size) {
    if (probe_should_fail()) return NULL;
    return probe_track(malloc(size));
}

static void *probe_calloc(size_t count, size_t size) {
    if (probe_should_fail()) return NULL;
    return probe_track(calloc(count, size));
}

static void probe_free(void *pointer) {
    if (!pointer) return;
    for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i) {
        if (probe_live[i] == pointer) {
            probe_live[i] = NULL;
            --probe_count;
            free(pointer);
            return;
        }
    }
    abort();
}

static void probe_exit(int code) {
    if (!probe_boundary_active) abort();
    probe_exit_code = code;
    longjmp(probe_boundary, 1);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#define exit probe_exit
#define main vo4_buffer_generated_main
#define VO4_RUNTIME_VALIDATE
#include "program.c"
#undef VO4_RUNTIME_VALIDATE
#undef main
#undef exit
#undef free
#undef calloc
#undef malloc

int vo4_generated_main(void) {
    if (vo4_buffer_generated_main() != 0 || probe_count != 0 ||
        probe_attempts < 2) return 1;

    probe_attempts = 0;
    probe_fail_at = 2;
    probe_boundary_active = 1;
    if (setjmp(probe_boundary) == 0) {
        vo4_buffer_generated_main();
        return 1;
    }
    probe_boundary_active = 0;
    if (probe_exit_code != EXIT_FAILURE || !probe_failed ||
        probe_attempts != probe_fail_at || probe_live_at_failure == 0 ||
        probe_count != 0) return 1;
    return 0;
}
