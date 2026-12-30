#include <stdint.h>

int64_t meo_probe_callback_receive(void);
void meo_probe_callback_send(void);
void meo_probe_callback_park(int64_t mode);
void meo_probe_callback_failed(int64_t mode);
int64_t meo_probe_callback_ready(int64_t mode);
