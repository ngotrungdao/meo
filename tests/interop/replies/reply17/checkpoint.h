#include <stdint.h>
typedef int (*CopyReply)(uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *);
int64_t checkCopy(int64_t, CopyReply, uint64_t);
int64_t exercise(int64_t);
