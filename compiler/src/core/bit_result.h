#pragma once
#include <stdint.h>
/* Shared by semantic constant evaluation and generated programs.
   Only unsigned values are shifted. Signed results are sign extended. */
static inline int fixed_width_bit_result(char op, uint64_t x, uint64_t y, unsigned width,
                          int sign, uint64_t mask, uint64_t *out) {
    uint64_t top = UINT64_C(1) << (width - 1);
    x &= mask;
    switch (op) {
    case '<':
    case '>':
        if (y >= width) return 0;
        if (op == '<') x <<= y;
        else if (sign && (x & top)) x = ~((~x & mask) >> y);
        else x >>= y;
        break;
    case '&': x &= y; break;
    case '|': x |= y; break;
    case '^': x ^= y; break;
    case '~': x = ~x; break;
    default: return 0;
    }
    x &= mask;
    *out = sign && (x & top) ? x | ~mask : x;
    return 1;
}
