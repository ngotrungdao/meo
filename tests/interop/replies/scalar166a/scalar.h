#ifndef MEO_SCALAR_REPLY_TEST_H
#define MEO_SCALAR_REPLY_TEST_H
#include <stdint.h>
typedef int (*Predicate)(uint64_t, int64_t, _Bool *);
typedef int (*Scalar)(uint64_t, uint32_t, uint32_t *);
typedef int (*FloatMap)(uint64_t, double, double *);
_Bool scalar_accept(int64_t seed, Predicate policy, uint64_t ticket);
uint32_t bits(uint32_t seed, Scalar policy, uint64_t ticket);
uint32_t letter(uint32_t seed, Scalar policy, uint64_t ticket);
double fraction(double seed, FloatMap policy, uint64_t ticket);
int64_t settled(void);
#endif
