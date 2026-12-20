#include <stdint.h>

int64_t vo_probe_callback_receive(void);
void vo_probe_callback_send(void);
void vo_probe_callback_park(int64_t mode);
void vo_probe_callback_failed(int64_t mode);
int64_t vo_probe_callback_ready(int64_t mode);
