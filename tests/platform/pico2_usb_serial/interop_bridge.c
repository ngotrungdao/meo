#include "interop_bridge.h"
#include "pico/stdlib.h"

int64_t vo4_pico_elapsed_us(int64_t delay_ms) {
    uint64_t start;
    uint64_t elapsed;

    if (delay_ms < 1 || delay_ms > 100) return -1;
    start = time_us_64();
    sleep_ms((uint32_t)delay_ms);
    elapsed = time_us_64() - start;
    if (elapsed > INT64_MAX) return -1;
    return (int64_t)elapsed;
}
