#include "core/bit_result.h"
static uint64_t meo_bit_operation(char op, uint64_t x, uint64_t y, unsigned width,
                                  int sign, uint64_t mask) {
    uint64_t result = 0;
    if (!fixed_width_bit_result(op, x, y, width, sign, mask, &result))
        meo_arithmetic_error();
    return result;
}

static int64_t meo_signed_bits(uint64_t bits) {
    return bits <= INT64_MAX ? (int64_t)bits : -1 - (int64_t)~bits;
}
