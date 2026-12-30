#pragma once
#include <stdint.h>
struct Pixel { int64_t number; uint32_t scalar; };
int64_t checkPixels(int (*)(uint64_t, const struct Pixel *, uint64_t, int64_t *), uint64_t);
int64_t change(uint64_t, int64_t, int (*)(uint64_t, uint64_t, int64_t, int64_t *), uint64_t);
int64_t project(const uint64_t *, uint64_t, int64_t, int (*)(uint64_t, const uint64_t *, uint64_t, int64_t *), uint64_t);
