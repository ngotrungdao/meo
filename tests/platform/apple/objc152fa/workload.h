/* One bounded workload, separate native implementations. */
#include <stdio.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static uint64_t now_ns(void) {
    LARGE_INTEGER t, hz;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&t);
    return (uint64_t)(t.QuadPart / hz.QuadPart) * 1000000000 +
           (uint64_t)(t.QuadPart % hz.QuadPart) * 1000000000 / hz.QuadPart;
}
#elif defined(__APPLE__)
#include <time.h>
static uint64_t now_ns(void) {
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
}
#else
#include <time.h>
static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return 0;
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
#endif

static long long measure_get(MEOProbeHandle b) {
    uint64_t start = now_ns();
    long long first = ref_get(b);
    uint64_t cold = now_ns() - start;
    long long sum = 0;
    start = now_ns();
    for (int i = 0; i < REPEATS; ++i)
        sum += ref_get(b);
    uint64_t repeated = now_ns() - start;
    printf("cold_ns=%llu\nrepeated_ns=%llu\ncalls=%d\ntotal=%lld\n",
           (unsigned long long)cold, (unsigned long long)repeated, REPEATS, sum);
    return first;
}

static int exercise(void);
int main(void) {
#ifdef __OBJC__
    @autoreleasepool {
        return exercise();
    }
#else
    int status = exercise();
#ifdef __linux__
    /* wait4 can include the Python launcher's pre-exec peak on Linux.
       Read the high-water mark of this executable's own address space. */
    FILE *info = fopen("/proc/self/status", "r");
    if (!info)
        return 4;
    char line[256];
    unsigned long kib = 0;
    while (fgets(line, sizeof(line), info)) {
        if (sscanf(line, "VmHWM: %lu kB", &kib) == 1)
            break;
    }
    if (fclose(info) || !kib)
        return 5;
    printf("peak_kib=%lu\n", kib);
#endif
    return status;
#endif
}
