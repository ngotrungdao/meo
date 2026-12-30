#include <stdint.h>
int64_t tiny_stream(uint8_t *, int64_t, void *);
int64_t pair_step(uint8_t *, int64_t, const uint8_t *, const uint8_t *, uint8_t *, int64_t, void *);
int64_t empty_step(uint8_t *, int64_t);
int64_t increment(uint8_t *, int64_t);
uint8_t *make_step(void);
void drop_step(uint8_t *);
int64_t add_step(uint8_t *, int64_t, const uint8_t *);
int64_t reject_data(uint8_t *, int64_t);
int64_t prefix(uint8_t *, int64_t);
int64_t oversized(uint8_t *, int64_t);
