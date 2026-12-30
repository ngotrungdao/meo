#ifndef MEO_TEST_SCALAR_QUERY
#define MEO_TEST_SCALAR_QUERY
#include <stdint.h>
typedef int (*Reply)(uint64_t, int64_t, int64_t *);
int64_t query(int64_t seed, Reply reply, uint64_t ticket);
int64_t settled(void);
int64_t trace(void);
int64_t exercise(int64_t mode);
#endif
