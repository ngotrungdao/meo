#ifndef MEO_STD_TIME_H
#define MEO_STD_TIME_H
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
static int64_t meoMonotonicMillis(void) {
    return (int64_t)GetTickCount64();
}
static int64_t meoUtcMillis(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t ticks = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    return (int64_t)(ticks / 10000) - INT64_C(11644473600000);
}
#else
#include <time.h>
static int64_t meoClockMillis(clockid_t id) {
    struct timespec ts;
    if (clock_gettime(id, &ts) != 0 || ts.tv_sec > (INT64_MAX - 999) / 1000 ||
        ts.tv_sec < INT64_MIN / 1000) return INT64_MIN;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int64_t meoMonotonicMillis(void) { return meoClockMillis(CLOCK_MONOTONIC); }
static int64_t meoUtcMillis(void) { return meoClockMillis(CLOCK_REALTIME); }
#endif
#endif
