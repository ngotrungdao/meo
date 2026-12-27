#include <stdint.h>

void *provider_start(int (*post)(void *, int64_t), void *context, void (*done)(void *));
void provider_stop(void *handle);
void record_delivery(int64_t value);
void fail_registration(void);
void check_refund(void);
void checkpoint(int64_t step);
