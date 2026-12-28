#pragma once
#include <stdint.h>
typedef int (*ByteReply)(uint64_t, const uint8_t *, uint64_t, int64_t *);
int64_t dispatchBytes(int64_t, ByteReply, uint64_t);
int64_t finished(void);
