#include <stdint.h>

void vo_probe_scheduler(void);
void vo_probe_io_cases(void);
void vo_probe_io_backend(void);
void vo_probe_io_race(void);
void vo_probe_io_park(void);
void vo_probe_io_delay(int64_t ms);
void vo_probe_io_timeout(void);
void vo_probe_io_wait(void);
void vo_probe_io_complete(void);
void vo_probe_io_retiring_child(void);
