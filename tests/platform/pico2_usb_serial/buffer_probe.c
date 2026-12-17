#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "buffer_bridge.h"

#ifndef VO4_BUFFER_MODE
#define VO4_BUFFER_MODE 0
#endif
#if VO4_BUFFER_MODE == 3
#include "pico/stdlib.h"
#endif

static void *probe_live[32];
static size_t probe_sizes[32];
static size_t probe_count;
static size_t probe_bytes;
static size_t probe_attempts;
static size_t probe_fail_at;
static size_t probe_live_at_failure;
static size_t probe_bytes_at_failure;
static int probe_failed;
static int probe_exit_code;
static int probe_boundary_active;
static jmp_buf probe_boundary;
static void *probe_resize_bytes;
static int probe_resize_marked;
static int probe_resize_released;
static size_t probe_checkpoints;
static size_t probe_checkpoint_attempts;

int64_t vo4_pico_buffer_iterations(void) {
    /* One generated main (and therefore one atexit registration) per image. */
    return VO4_BUFFER_MODE == 3 ? 128 : (VO4_BUFFER_MODE == 0 ? 2 : 1);
}

int64_t vo4_pico_buffer_checkpoint(void) {
    if (probe_count != 0 || probe_bytes != 0 || !probe_resize_marked ||
        probe_attempts != probe_checkpoint_attempts + 7) return 0;
    probe_checkpoint_attempts = probe_attempts;
    probe_resize_marked = 0;
    ++probe_checkpoints;
#if VO4_BUFFER_MODE == 0
    /* After one successful lifetime, fail the next buffer's backing store. */
    probe_fail_at = probe_attempts + 2;
#elif VO4_BUFFER_MODE == 3
    sleep_ms(10);
#endif
    return 1;
}

static void *probe_track(void *pointer, size_t size) {
    if (!pointer) return NULL;
    for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i) {
        if (!probe_live[i]) {
            probe_live[i] = pointer;
            probe_sizes[i] = size;
            ++probe_count;
            probe_bytes += size;
            if (probe_bytes > 512) abort();
            return pointer;
        }
    }
    abort();
}

static int probe_should_fail(void) {
    ++probe_attempts;
    if (probe_attempts != probe_fail_at) return 0;
    if (VO4_BUFFER_MODE == 2) {
        static const unsigned char expected[] = {165, 164, 218, 37, 90, 143, 240, 15};
        int found = 0;
        for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i)
            if (probe_live[i] == probe_resize_bytes && probe_sizes[i] == sizeof(expected))
                found = 1;
        if (!found || probe_count < 2 || probe_bytes <= 8 ||
            memcmp(probe_resize_bytes, expected, sizeof(expected)) != 0) abort();
    }
    probe_failed = 1;
    probe_live_at_failure = probe_count;
    probe_bytes_at_failure = probe_bytes;
    return 1;
}

static void *probe_malloc(size_t size) {
    if (VO4_BUFFER_MODE == 2 && probe_resize_marked &&
        probe_attempts + 1 == probe_fail_at) abort();
    if (probe_should_fail()) return NULL;
    return probe_track(malloc(size), size);
}

static void *probe_calloc(size_t count, size_t size) {
    if (VO4_BUFFER_MODE == 2 && probe_resize_marked &&
        probe_attempts + 1 == probe_fail_at && (count != 16 || size != 1)) abort();
    if (probe_should_fail()) return NULL;
    if (size && count > SIZE_MAX / size) abort();
    return probe_track(calloc(count, size), count * size);
}

static void probe_free(void *pointer) {
    if (!pointer) return;
    for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i) {
        if (probe_live[i] == pointer) {
            if (VO4_BUFFER_MODE == 2 && probe_failed &&
                pointer == probe_resize_bytes) {
                static const unsigned char expected[] = {165, 164, 218, 37, 90, 143, 240, 15};
                if (probe_sizes[i] != sizeof(expected) ||
                    memcmp(pointer, expected, sizeof(expected)) != 0) abort();
                probe_resize_released = 1;
            }
            probe_live[i] = NULL;
            probe_bytes -= probe_sizes[i];
            probe_sizes[i] = 0;
            --probe_count;
            free(pointer);
            return;
        }
    }
    abort();
}

int64_t vo4_pico_before_resize(void *data, int64_t length) {
    static const unsigned char expected[] = {165, 164, 218, 37, 90, 143, 240, 15};
    int found = 0;
    for (size_t i = 0; i < sizeof(probe_live) / sizeof(probe_live[0]); ++i)
        if (probe_live[i] == data && probe_sizes[i] == sizeof(expected)) found = 1;
    if (!found || length != 8 || probe_count < 2 || probe_bytes <= 8 ||
        memcmp(data, expected, sizeof(expected)) != 0) return 0;
    probe_resize_marked = 1;
    probe_resize_bytes = data;
    if (VO4_BUFFER_MODE == 2) probe_fail_at = probe_attempts + 1;
    return 1;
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
#if VO4_BUFFER_MODE == 3
    if (vo4_buffer_generated_main() != 0 || probe_checkpoints != 128 ||
        probe_attempts != 128 * 7 || probe_count != 0 || probe_bytes != 0) return 1;
    return 0;
#else
#if VO4_BUFFER_MODE == 1
    probe_fail_at = 1;
#endif
    probe_boundary_active = 1;
    if (setjmp(probe_boundary) == 0) {
        vo4_buffer_generated_main();
        return 1;
    }
    probe_boundary_active = 0;
    if (probe_exit_code != EXIT_FAILURE || !probe_failed ||
        probe_attempts != probe_fail_at || probe_count != 0 || probe_bytes != 0) return 1;
#if VO4_BUFFER_MODE == 1
    if (probe_checkpoints != 0 || probe_live_at_failure != 0 ||
        probe_bytes_at_failure != 0) return 1;
#elif VO4_BUFFER_MODE == 2
    if (probe_checkpoints != 0 || !probe_resize_marked || !probe_resize_released ||
        probe_live_at_failure < 2 || probe_bytes_at_failure <= 8) return 1;
#else
    if (probe_checkpoints != 1 || probe_live_at_failure != 1 ||
        probe_bytes_at_failure == 0) return 1;
#endif
    return 0;
#endif
}
