/* Benchmark-only observations of this process. No hooks in the SDL package. */
#ifndef MEO_LAKE_METRICS_H
#define MEO_LAKE_METRICS_H
#include <stdint.h>
int64_t lake_wall_ns(void);
int64_t lake_cpu_ns(void);
int64_t lake_cycles(void);
int64_t lake_peak_bytes(void);
#endif
