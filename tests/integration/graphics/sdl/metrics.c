#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#include <realtimeapiset.h>

/* GetProcessTimes can return identical values across a short idle interval.
   Report the independent cycle counter in its own units. */
int64_t lake_cycles(void) {
    ULONG64 cycles;
    if (!QueryProcessCycleTime(GetCurrentProcess(), &cycles) || cycles > INT64_MAX) return -1;
    return (int64_t)cycles;
}

int64_t lake_wall_ns(void) {
    LARGE_INTEGER counter, frequency;
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter) ||
        frequency.QuadPart <= 0) return -1;
    uint64_t n = counter.QuadPart, hz = frequency.QuadPart;
    return (int64_t)(n / hz * 1000000000 + n % hz * 1000000000 / hz);
}

int64_t lake_cpu_ns(void) {
    FILETIME born, ended, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &born, &ended, &kernel, &user)) return -1;
    uint64_t k = ((uint64_t)kernel.dwHighDateTime << 32) | kernel.dwLowDateTime;
    uint64_t u = ((uint64_t)user.dwHighDateTime << 32) | user.dwLowDateTime;
    return (int64_t)((k + u) * 100);
}

int64_t lake_peak_bytes(void) {
    PROCESS_MEMORY_COUNTERS info;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof info)) return -1;
    return (int64_t)info.PeakWorkingSetSize;
}
#else
#include <sys/resource.h>
#include <time.h>

int64_t lake_cycles(void) { return 0; }  /* Windows-only supplementary counter. */

int64_t lake_wall_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return -1;
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

int64_t lake_cpu_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t)) return -1;
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

int64_t lake_peak_bytes(void) {
#ifdef __APPLE__
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage)) return -1;
    return usage.ru_maxrss;
#else
    /* Linux wait4 can include memory from the launcher before exec. */
    FILE *status = fopen("/proc/self/status", "r");
    if (!status) return -1;
    char line[256];
    long long kib = 0;
    while (fgets(line, sizeof line, status)) {
        if (sscanf(line, "VmHWM: %lld kB", &kib) == 1) break;
    }
    if (fclose(status) || kib <= 0 || kib > INT64_MAX / 1024) return -1;
    return kib * 1024;
#endif
}
#endif
