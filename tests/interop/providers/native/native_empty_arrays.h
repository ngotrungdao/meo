#include <stdint.h>
#include <stdbool.h>

struct EmptyItem { int32_t value; };
int empty_bytes(uint8_t *, const uint8_t *, const uint8_t *);
int empty_ints(int32_t *, const int32_t *, const int32_t *);
int empty_bools(_Bool *, const _Bool *, const _Bool *);
int empty_alias(int *, const int *, const int *);
int empty_structs(struct EmptyItem *, const struct EmptyItem *, const struct EmptyItem *);
