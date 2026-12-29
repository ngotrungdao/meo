#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#else
#include <windows.h>
#endif
#include "shared.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static double micros(void) {
#ifdef _WIN32
    LARGE_INTEGER tick, rate;
    QueryPerformanceFrequency(&rate);
    QueryPerformanceCounter(&tick);
    return 1e6 * tick.QuadPart / rate.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return 1e6 * t.tv_sec + 0.001 * t.tv_nsec;
#endif
}

int main(void) {
    meo_context *a = NULL, *b = NULL;
    meo_buffer output = {0};
    int64_t value = 0;
    const unsigned char label[] = "M\xc3\xa9o";
    const char expected[] = "[\"M\\u00e9o\",42]";
    int failed = 1;
    double start = micros();
    if (!meo_abi_compatible(meo_p6_shared_abi_version(), meo_p6_shared_ABI_VERSION) ||
        meo_p6_shared_context_create(&a) != MEO_OK ||
        meo_p6_shared_context_create(&b) != MEO_OK) goto done;
    fprintf(stderr, "two contexts us=%.2f\n", micros() - start);
    if (meo_p6_shared_next(a, &value) != MEO_OK || value != 1 ||
        meo_p6_shared_next(a, &value) != MEO_OK || value != 2 ||
        meo_p6_shared_next(b, &value) != MEO_OK || value != 1) goto done;
    if (meo_p6_shared_report(a, (const unsigned char *)"!", 1, &output) != MEO_EXCEPTION ||
        output.data || output.length) goto done;
    meo_error error;
    if (meo_p6_shared_last_error(a, &error) != MEO_OK || !error.name ||
        !strstr(error.name, "InvalidRecord") || !error.path || !strstr(error.path, "api.meo") ||
        error.line <= 0) goto done;
    fprintf(stderr, "InvalidRecord api.meo:%d\n", (int)error.line);
    start = micros();
    for (int i = 0; i < 32; ++i)
        if (meo_p6_shared_next(a, &value) != MEO_OK || value != i + 3) goto done;
    fprintf(stderr, "mean scalar us=%.3f\n", (micros() - start) / 32);
    start = micros();
    if (meo_p6_shared_report(a, label, sizeof label - 1, &output) != MEO_OK ||
        output.length != sizeof expected - 1 || memcmp(output.data, expected, output.length)) goto done;
    fprintf(stderr, "report including copy us=%.2f\n", micros() - start);
    failed = 0;
done:
    if (output.data && meo_p6_shared_buffer_release(&output) != MEO_OK) failed = 1;
    if (b && meo_p6_shared_context_destroy(b) != MEO_OK) failed = 1;
    if (a && meo_p6_shared_context_destroy(a) != MEO_OK) failed = 1;
    if (!failed) puts("shared OK");
    return failed;
}
