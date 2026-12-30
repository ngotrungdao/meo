#include <stdint.h>

uint8_t *field_open(int64_t value);
uint8_t *field_copy(void *item, int64_t delta);
int64_t field_pair(uint8_t *data, int64_t size, const uint8_t *left, const uint8_t *right);
void field_drop(uint8_t *item);
int64_t field_opens(void);
int64_t field_drops(void);
int64_t field_started(void);
void field_resume(void);
int64_t field_work(uint8_t *data, int64_t size, const uint8_t *item, void *context);
