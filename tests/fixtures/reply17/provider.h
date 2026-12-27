#ifndef REPLY17_H
#define REPLY17_H
#include <stdint.h>
struct Point { int64_t x, y; };
struct Box { struct Point origin; int slots[3]; uint8_t bytes[48]; };
int64_t decide(int64_t, int (*)(uint64_t, int64_t, int64_t, _Bool *), uint64_t);
int64_t mixed(int64_t, int64_t, int64_t, int64_t, int (*)(uint64_t, int64_t, _Bool, double, uint32_t, int64_t *), uint64_t);
int64_t moveBox(int (*)(uint64_t, struct Box, int64_t, struct Box *), uint64_t);
int64_t point(int (*)(uint64_t, struct Point, struct Point *), uint64_t);
int64_t label(int64_t, int (*)(uint64_t, const uint8_t *, uint64_t, const uint8_t *, uint64_t, uint8_t *, uint64_t, uint64_t *), uint64_t);
int64_t acceptLabel(int (*)(uint64_t, const uint8_t *, uint64_t, _Bool *), uint64_t);
int64_t sample(int64_t, int (*)(uint64_t, const int64_t *, uint64_t, const int64_t *, uint64_t, const int64_t *, uint64_t, const int64_t *, uint64_t, int64_t *), uint64_t);
int64_t consult(uint64_t, uint64_t, int64_t, uint64_t, int (*)(uint64_t, uint64_t, int64_t *), uint64_t);
int64_t settled(void);
#endif
