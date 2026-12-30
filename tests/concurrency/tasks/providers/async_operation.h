#include <stdint.h>

void meo_probe_scheduler(void);
void meo_probe_io_cases(void);
void meo_probe_io_backend(void);
void meo_probe_io_race(void);
void meo_probe_io_park(void);
void meo_probe_io_delay(int64_t ms);
void meo_probe_io_timeout(void);
void meo_probe_io_wait(void);
void meo_probe_io_complete(void);
void meo_probe_io_retiring_child(void);
