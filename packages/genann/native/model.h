#ifndef MEO_DENSE_MODEL_H
#define MEO_DENSE_MODEL_H
#include <stdint.h>
uint8_t *ga_new(void);
void ga_drop(uint8_t *owner);
int64_t ga_weight(void *owner, int64_t index, double value);
double ga_run(void *owner, double x, double y);
#endif
